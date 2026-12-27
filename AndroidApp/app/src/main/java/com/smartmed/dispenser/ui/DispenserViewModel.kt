package com.smartmed.dispenser.ui

import android.app.Application
import android.content.Context
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.smartmed.dispenser.data.FirebaseRepository
import com.smartmed.dispenser.model.DeviceStatus
import com.smartmed.dispenser.model.DispenserAnalytics
import com.smartmed.dispenser.model.DispenserSlot
import com.smartmed.dispenser.model.DispensingEvent
import com.smartmed.dispenser.model.MedicineAlarm
import com.smartmed.dispenser.model.UserProfile
import com.smartmed.dispenser.notifications.AlarmScheduler
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID

data class DispenserUiState(
    val isSignedIn: Boolean = false,
    val userId: String = "",
    val userName: String = "",
    val userEmail: String = "",
    val apiKey: String = "",
    val apiKeyStatus: String = "active",
    val apiKeyCreatedAt: Long = 0L,
    val deviceId: String = FirebaseRepository.DEFAULT_DEVICE_ID,
    val deviceStatus: DeviceStatus = DeviceStatus(),
    val isHardwareOnline: Boolean = false,
    val alarmsRevision: Long = 0L,
    val slotsRevision: Long = 0L,
    val slots: List<DispenserSlot> = FirebaseRepository.defaultSlots(),
    val alarms: List<MedicineAlarm> = emptyList(),
    val history: List<DispensingEvent> = emptyList(),
    val analytics: DispenserAnalytics = DispenserAnalytics(),
    val isLoading: Boolean = false,
    val statusMessage: String? = null,
    val errorMessage: String? = null
) {
    /** True when ESP8266 has confirmed receipt of the latest alarm revision in EEPROM. */
    val isEspAlarmSynced: Boolean
        get() = alarmsRevision > 0L && deviceStatus.syncedRevision >= alarmsRevision

    /** True when ESP8266 has confirmed receipt of the latest 8-slot medicine map in EEPROM. */
    val isEspSlotsSynced: Boolean
        get() = slotsRevision > 0L && deviceStatus.syncedSlotsRevision >= slotsRevision
}

class DispenserViewModel(
    application: Application
) : AndroidViewModel(application) {

    private val repository = FirebaseRepository()
    private val sessionPrefs = application.getSharedPreferences(SESSION_PREFS_NAME, Context.MODE_PRIVATE)
    private val _uiState = MutableStateFlow(DispenserUiState())
    val uiState: StateFlow<DispenserUiState> = _uiState.asStateFlow()

    private var deviceObserversJob: Job? = null
    private var heartbeatWatchdogJob: Job? = null
    private var manualFallbackSignedIn: Boolean = false
    private var wasHardwareOnline: Boolean = false
    private var offlineNotifiedForSession: Boolean = false
    private var pushedTimeOnConnect: Boolean = false

    init {
        viewModelScope.launch {
            repository.observeAuthUser().collect { user ->
                if (user == null) {
                    manualFallbackSignedIn = false
                    stopObservers()
                    _uiState.value = DispenserUiState(isSignedIn = false)
                } else {
                    val saved = loadPersistedSession()
                    // Ignore anonymous FirebaseAuth callbacks when a real email session is active/persisted
                    if (manualFallbackSignedIn && user.email.isNullOrBlank() && saved != null) {
                        return@collect
                    }
                    val preferredName = saved?.name?.takeIf { it.isNotBlank() }
                    val preferredEmail = saved?.email?.takeIf { it.isNotBlank() && it != "user@medikit.app" }
                    _uiState.update {
                        it.copy(
                            isSignedIn = true,
                            userId = user.uid,
                            userName = user.displayName?.takeIf { n -> n.isNotBlank() } ?: preferredName.orEmpty(),
                            userEmail = user.email?.takeIf { e -> e.isNotBlank() } ?: preferredEmail.orEmpty(),
                            isLoading = saved == null
                        )
                    }
                    val profile = runCatching {
                        repository.ensurePermanentApiKey(user, preferredName, preferredEmail)
                    }.getOrNull()
                    if (profile != null) {
                        savePersistedSession(profile)
                        _uiState.update {
                            it.copy(
                                userName = profile.name,
                                userEmail = profile.email,
                                apiKey = profile.apiKey,
                                apiKeyStatus = profile.apiKeyStatus,
                                apiKeyCreatedAt = profile.apiKeyCreatedAt
                            )
                        }
                        loadLinkedDevice(profile.uid, profile.apiKey)
                    } else if (saved != null) {
                        loadLinkedDevice(saved.uid, saved.apiKey)
                    } else {
                        loadLinkedDevice(user.uid, _uiState.value.apiKey)
                    }
                }
            }
        }
    }

    private fun stopObservers() {
        deviceObserversJob?.cancel()
        heartbeatWatchdogJob?.cancel()
    }

    private suspend fun loadLinkedDevice(userId: String, apiKey: String) {
        val devId = repository.fetchLinkedDeviceId(userId)
        repository.ensureDefaultDeviceNodes(apiKey, devId)
        repository.pushPhoneTimeForRtcSync(apiKey, devId)
        _uiState.update {
            it.copy(
                deviceId = devId,
                deviceStatus = it.deviceStatus.copy(deviceId = devId),
                isLoading = false,
                errorMessage = null
            )
        }
        startDeviceObservers(apiKey, devId)
    }

    private fun startDeviceObservers(apiKey: String, deviceId: String) {
        stopObservers()
        wasHardwareOnline = false
        offlineNotifiedForSession = false
        pushedTimeOnConnect = false

        deviceObserversJob = viewModelScope.launch {
            launch { repository.syncFcmToken(apiKey, deviceId) }

            launch {
                repository.observeDeviceStatus(apiKey, deviceId).collect { status ->
                    val onlineNow = status.isOnline
                    if (onlineNow) {
                        wasHardwareOnline = true
                        offlineNotifiedForSession = false
                        if (!pushedTimeOnConnect) {
                            pushedTimeOnConnect = true
                            launch { repository.pushPhoneTimeForRtcSync(apiKey, deviceId) }
                        }
                    } else if (wasHardwareOnline && !offlineNotifiedForSession) {
                        offlineNotifiedForSession = true
                        pushedTimeOnConnect = false
                        AlarmScheduler.notifyDispenserOffline(getApplication(), deviceId)
                    }
                    _uiState.update {
                        it.copy(
                            deviceStatus = status,
                            isHardwareOnline = onlineNow
                        )
                    }
                }
            }

            launch {
                repository.observeAlarmsRevision(apiKey, deviceId).collect { rev ->
                    _uiState.update { it.copy(alarmsRevision = rev) }
                }
            }

            launch {
                repository.observeSlotsRevision(apiKey, deviceId).collect { rev ->
                    _uiState.update { it.copy(slotsRevision = rev) }
                }
            }

            launch {
                repository.observeSlots(apiKey, deviceId).collect { slotList ->
                    _uiState.update { cur ->
                        cur.copy(
                            slots = slotList,
                            analytics = computeAnalytics(slotList, cur.history)
                        )
                    }
                }
            }

            launch {
                repository.observeAlarms(apiKey, deviceId).collect { alarmList ->
                    AlarmScheduler.syncAlarms(getApplication(), alarmList)
                    _uiState.update { it.copy(alarms = alarmList) }
                }
            }

            launch {
                repository.observeHistory(apiKey, deviceId).collect { events ->
                    _uiState.update { cur ->
                        cur.copy(
                            history = events,
                            analytics = computeAnalytics(cur.slots, events)
                        )
                    }
                }
            }
        }

        // Periodic tick so online/offline UI badge refreshes accurately even if Firebase is quiet
        heartbeatWatchdogJob = viewModelScope.launch {
            while (isActive) {
                delay(15_000L)
                val status = _uiState.value.deviceStatus
                val onlineNow = status.isOnline
                if (!onlineNow && wasHardwareOnline && !offlineNotifiedForSession) {
                    offlineNotifiedForSession = true
                    pushedTimeOnConnect = false
                    AlarmScheduler.notifyDispenserOffline(getApplication(), deviceId)
                    _uiState.update {
                        it.copy(
                            isHardwareOnline = false,
                            deviceStatus = status.copy(onlineFlag = false),
                            statusMessage = "Dispenser offline — ESP8266 RTC & phone alarms remain active"
                        )
                    }
                } else if (onlineNow != _uiState.value.isHardwareOnline) {
                    _uiState.update { it.copy(isHardwareOnline = onlineNow) }
                }
            }
        }
    }

    private fun computeAnalytics(
        slots: List<DispenserSlot>,
        history: List<DispensingEvent>
    ): DispenserAnalytics {
        val totalLoaded = slots.count { it.filled }
        val assignedSlots = slots.count { it.isAssigned }
        val totalGivenFromSlots = slots.sumOf { it.givenQty.coerceAtLeast(0) }
        val totalGivenFromHistory = history.sumOf { it.dispensedQty.coerceAtLeast(0) }
        val totalGiven = maxOf(totalGivenFromSlots, totalGivenFromHistory)
        val completed = history.count {
            it.status.equals("completed", ignoreCase = true) ||
                it.status.equals("partial", ignoreCase = true)
        }
        val failed = history.count { it.status.equals("failed", ignoreCase = true) }
        return DispenserAnalytics(
            totalGiven = totalGiven,
            totalLoaded = totalLoaded,
            totalCapacity = DeviceStatus.TOTAL_SLOTS,
            assignedSlots = assignedSlots,
            completedEvents = completed,
            failedEvents = failed
        )
    }

    fun signInWithGoogleIdToken(
        idToken: String,
        preferredName: String? = null,
        preferredEmail: String? = null
    ) {
        launchAction("Signed in with Google — API key synced") {
            val profile = repository.signInWithGoogleIdToken(idToken, preferredName, preferredEmail)
            manualFallbackSignedIn = true
            savePersistedSession(profile)
            _uiState.update {
                it.copy(
                    isSignedIn = true,
                    userId = profile.uid,
                    userName = profile.name,
                    userEmail = profile.email,
                    apiKey = profile.apiKey,
                    apiKeyStatus = profile.apiKeyStatus,
                    apiKeyCreatedAt = profile.apiKeyCreatedAt
                )
            }
            loadLinkedDevice(profile.uid, profile.apiKey)
        }
    }

    fun signInWithGoogleFallback(
        accountName: String?,
        accountEmail: String?,
        reason: String
    ) {
        showError("$reason: Firebase did not authenticate this Google account.")
    }

    fun signIn(email: String, password: String) {
        launchAction("Signed in — API key synced") {
            val profile = repository.signIn(email, password)
            manualFallbackSignedIn = true
            savePersistedSession(profile)
            _uiState.update {
                it.copy(
                    isSignedIn = true,
                    userId = profile.uid,
                    userName = profile.name,
                    userEmail = profile.email,
                    apiKey = profile.apiKey,
                    apiKeyStatus = profile.apiKeyStatus,
                    apiKeyCreatedAt = profile.apiKeyCreatedAt
                )
            }
            loadLinkedDevice(profile.uid, profile.apiKey)
        }
    }

    fun register(email: String, password: String, fullName: String) {
        launchAction("Account created — API key ready") {
            val profile = repository.register(email, password, fullName)
            manualFallbackSignedIn = true
            savePersistedSession(profile)
            _uiState.update {
                it.copy(
                    isSignedIn = true,
                    userId = profile.uid,
                    userName = profile.name,
                    userEmail = profile.email,
                    apiKey = profile.apiKey,
                    apiKeyStatus = profile.apiKeyStatus,
                    apiKeyCreatedAt = profile.apiKeyCreatedAt
                )
            }
            loadLinkedDevice(profile.uid, profile.apiKey)
        }
    }

    fun signOut() {
        manualFallbackSignedIn = false
        clearPersistedSession()
        stopObservers()
        AlarmScheduler.syncAlarms(getApplication(), emptyList())
        runCatching { repository.signOut() }
        _uiState.value = DispenserUiState(isSignedIn = false)
    }

    fun updateDeviceId(newDeviceId: String) {
        val clean = newDeviceId.trim().ifBlank { FirebaseRepository.DEFAULT_DEVICE_ID }
        val uid = _uiState.value.userId
        val apiKey = _uiState.value.apiKey
        _uiState.update {
            it.copy(
                deviceId = clean,
                deviceStatus = it.deviceStatus.copy(deviceId = clean),
                statusMessage = "Linked to dispenser $clean"
            )
        }
        viewModelScope.launch {
            if (uid.isNotBlank()) {
                runCatching { repository.linkDeviceId(uid, apiKey, clean) }
            }
            startDeviceObservers(apiKey, clean)
        }
    }

    fun syncRtcClockNow() {
        val state = _uiState.value
        viewModelScope.launch {
            runCatching { repository.pushPhoneTimeForRtcSync(state.apiKey, state.deviceId) }
                .onSuccess {
                    showStatusMessage("Local time sent to ${state.deviceId} for DS3231 RTC sync")
                }
                .onFailure {
                    showError("Could not send RTC timestamp right now")
                }
        }
    }

    /**
     * Customizes one physical compartment (Slot 1..8) with its medicine name,
     * dosage, and loaded/empty flag, syncing directly to ESP8266 EEPROM.
     */
    fun saveSlot(slotNumber: Int, name: String, dosage: String, filled: Boolean) {
        if (slotNumber !in 1..DeviceStatus.TOTAL_SLOTS) return
        val cleanName = name.trim()
        val cleanDosage = dosage.trim()
        val state = _uiState.value
        val devId = state.deviceId
        val apiKey = state.apiKey

        var updatedSlot = FirebaseRepository.defaultSlot(slotNumber)
        var updatedMask = state.deviceStatus.slotFilledMask
        _uiState.update { cur ->
            val newSlots = cur.slots.map { slot ->
                if (slot.slotNumber == slotNumber) {
                    val edited = slot.copy(
                        name = cleanName,
                        dosage = cleanDosage,
                        filled = filled
                    )
                    updatedSlot = edited
                    edited
                } else slot
            }
            updatedMask = FirebaseRepository.computeSlotMask(newSlots)
            val newAlarms = cur.alarms.map { alm ->
                if (alm.slotNumber == slotNumber) alm.copy(medicineName = updatedSlot.displayName) else alm
            }
            val label = if (cleanName.isNotBlank()) cleanName else "Empty"
            val stateLabel = if (filled) "Loaded" else "Empty"
            cur.copy(
                slots = newSlots,
                alarms = newAlarms,
                deviceStatus = cur.deviceStatus.copy(slotFilledMask = updatedMask),
                analytics = computeAnalytics(newSlots, cur.history),
                statusMessage = "Slot $slotNumber saved: $label ($stateLabel)"
            )
        }

        viewModelScope.launch {
            runCatching { repository.saveSlot(apiKey, devId, updatedSlot, updatedMask) }
                .onSuccess { rev -> _uiState.update { it.copy(slotsRevision = rev) } }
                .onFailure { showError("Saved locally (offline); will sync when online.") }
        }
    }

    fun setAllSlotsFilled(filled: Boolean) {
        val state = _uiState.value
        val newSlots = state.slots.map { it.copy(filled = filled) }
        val newMask = if (filled) 0xFF else 0x00
        _uiState.update { cur ->
            cur.copy(
                slots = newSlots,
                deviceStatus = cur.deviceStatus.copy(slotFilledMask = newMask),
                analytics = computeAnalytics(newSlots, cur.history),
                statusMessage = if (filled) "All 8 slots marked loaded" else "All 8 slots cleared"
            )
        }
        viewModelScope.launch {
            runCatching {
                repository.setAllSlotsFilled(state.apiKey, state.deviceId, newSlots, filled)
            }.onSuccess { rev ->
                _uiState.update { it.copy(slotsRevision = rev) }
            }.onFailure {
                showError("Could not update slots on cloud right now.")
            }
        }
    }

    /**
     * Adds an alarm linked to a specific physical slot (1..8) with multiple daily
     * times and optional skip dates ("YYYY-MM-DD").
     */
    fun saveAlarm(
        slotNumber: Int,
        times: List<String>,
        quantity: Int,
        skipDates: List<String>,
        enabled: Boolean = true
    ) {
        val validTimes = times.map { it.trim() }.filter { isValidHhMm(it) }.distinct().sorted()
        if (validTimes.isEmpty()) {
            showError("Add at least one valid time (HH:mm).")
            return
        }
        val state = _uiState.value
        val safeSlot = slotNumber.coerceIn(1, DeviceStatus.TOTAL_SLOTS)
        val slot = state.slots.firstOrNull { it.slotNumber == safeSlot }
            ?: FirebaseRepository.defaultSlot(safeSlot)
        val safeQty = quantity.coerceIn(1, DeviceStatus.TOTAL_SLOTS)
        val validSkips = skipDates.map { it.trim() }.filter { isValidDateYmd(it) }.distinct().sorted()

        val newAlarm = MedicineAlarm(
            id = "alm_" + UUID.randomUUID().toString().take(8),
            slotNumber = safeSlot,
            medicineName = slot.displayName,
            times = validTimes,
            quantity = safeQty,
            enabled = enabled,
            skipDates = validSkips
        )

        val updatedAlarms = (state.alarms + newAlarm)
            .sortedBy { it.times.firstOrNull() ?: "23:59" }

        AlarmScheduler.syncAlarms(getApplication(), updatedAlarms)
        _uiState.update {
            it.copy(
                alarms = updatedAlarms,
                statusMessage = "Alarm set for Slot $safeSlot (${slot.displayName}) — syncing to ESP8266 RTC"
            )
        }

        viewModelScope.launch {
            runCatching { repository.saveAlarm(state.apiKey, state.deviceId, newAlarm) }
                .onSuccess { rev -> _uiState.update { it.copy(alarmsRevision = rev) } }
                .onFailure { showError("Phone alarm active; ESP8266 sync queued until online.") }
        }
    }

    fun toggleAlarm(alarmId: String, enabled: Boolean) {
        val state = _uiState.value
        val updated = state.alarms.map { if (it.id == alarmId) it.copy(enabled = enabled) else it }
        AlarmScheduler.syncAlarms(getApplication(), updated)
        _uiState.update { it.copy(alarms = updated) }
        viewModelScope.launch {
            runCatching { repository.toggleAlarm(state.apiKey, state.deviceId, alarmId, enabled) }
                .onSuccess { rev -> _uiState.update { it.copy(alarmsRevision = rev) } }
        }
    }

    fun deleteAlarm(alarmId: String) {
        val state = _uiState.value
        val updated = state.alarms.filterNot { it.id == alarmId }
        AlarmScheduler.syncAlarms(getApplication(), updated)
        _uiState.update {
            it.copy(
                alarms = updated,
                statusMessage = "Alarm deleted — removing from ESP8266 EEPROM on sync"
            )
        }
        viewModelScope.launch {
            runCatching { repository.deleteAlarm(state.apiKey, state.deviceId, alarmId) }
                .onSuccess { rev -> _uiState.update { it.copy(alarmsRevision = rev) } }
        }
    }

    /**
     * Sends an instant drop command targeting Slot 1..8. When online, ESP8266
     * rotates the 360° wheel to that exact slot and cycles the 180° gate.
     */
    fun dropSlotNow(slotNumber: Int, quantity: Int = 1) {
        val state = _uiState.value
        val slot = state.slots.firstOrNull { it.slotNumber == slotNumber } ?: return
        val dropQty = quantity.coerceIn(1, DeviceStatus.TOTAL_SLOTS)
        val devId = state.deviceId
        val apiKey = state.apiKey
        val online = state.isHardwareOnline

        if (!online) {
            val nowMs = System.currentTimeMillis()
            val event = DispensingEvent(
                id = "evt_$nowMs",
                slotNumber = slot.slotNumber,
                medicineName = slot.displayName,
                scheduledQty = dropQty,
                dispensedQty = 1,
                source = "manual_app",
                status = "completed",
                timestampMs = nowMs,
                dateStr = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date(nowMs))
            )
            var updatedMask = state.deviceStatus.slotFilledMask
            _uiState.update { cur ->
                val newSlots = cur.slots.map {
                    if (it.slotNumber == slot.slotNumber) {
                        it.copy(filled = false, givenQty = it.givenQty + 1)
                    } else it
                }
                updatedMask = FirebaseRepository.computeSlotMask(newSlots)
                val newHistory = listOf(event) + cur.history
                cur.copy(
                    slots = newSlots,
                    history = newHistory,
                    deviceStatus = cur.deviceStatus.copy(slotFilledMask = updatedMask),
                    analytics = computeAnalytics(newSlots, newHistory),
                    statusMessage = "Recorded drop: Slot ${slot.slotNumber} (${slot.displayName}) — device offline"
                )
            }
            viewModelScope.launch {
                runCatching {
                    repository.logAppFallbackDrop(apiKey, devId, slot, updatedMask)
                }
            }
        } else {
            val localIp = state.deviceStatus.localIp
            _uiState.update {
                it.copy(statusMessage = "Command sent — moving $devId to Slot ${slot.slotNumber} (${slot.displayName})...")
            }
            viewModelScope.launch {
                val localAccepted = if (localIp.isNotBlank()) {
                    runCatching { repository.sendLocalDropCommand(localIp, apiKey, slot, dropQty) }
                        .getOrDefault(false)
                } else false
                if (localAccepted) {
                    showStatusMessage("Hardware accepted Slot ${slot.slotNumber} immediately")
                } else {
                    runCatching {
                        repository.sendManualDropCommand(apiKey, devId, slot, dropQty)
                    }.onSuccess {
                        showStatusMessage("Command queued for Slot ${slot.slotNumber}")
                    }.onFailure {
                        showError("Failed to send drop command to hardware.")
                    }
                }
            }
        }
    }

    fun showStatusMessage(message: String) {
        _uiState.update { it.copy(statusMessage = message) }
    }

    fun showError(message: String) {
        _uiState.update { it.copy(errorMessage = message) }
    }

    fun clearMessages() {
        _uiState.update { it.copy(statusMessage = null, errorMessage = null) }
    }

    private fun launchAction(successMsg: String?, block: suspend () -> Unit) {
        viewModelScope.launch {
            _uiState.update { it.copy(isLoading = true, errorMessage = null, statusMessage = null) }
            runCatching { block() }
                .onSuccess {
                    _uiState.update { it.copy(isLoading = false, statusMessage = successMsg) }
                }
                .onFailure { e ->
                    _uiState.update {
                        it.copy(
                            isLoading = false,
                            errorMessage = e.localizedMessage ?: "Operation failed"
                        )
                    }
                }
        }
    }

    private fun savePersistedSession(profile: UserProfile) {
        sessionPrefs.edit()
            .putBoolean(KEY_IS_SIGNED_IN, true)
            .putString(KEY_UID, profile.uid)
            .putString(KEY_NAME, profile.name)
            .putString(KEY_EMAIL, profile.email)
            .putString(KEY_API_KEY, profile.apiKey)
            .putString(KEY_API_STATUS, profile.apiKeyStatus)
            .putLong(KEY_API_CREATED_AT, profile.apiKeyCreatedAt)
            .apply()
    }

    private fun loadPersistedSession(): UserProfile? {
        if (!sessionPrefs.getBoolean(KEY_IS_SIGNED_IN, false)) return null
        val uid = sessionPrefs.getString(KEY_UID, "").orEmpty()
        val apiKey = sessionPrefs.getString(KEY_API_KEY, "").orEmpty()
        if (uid.isBlank() || apiKey.isBlank()) return null
        return UserProfile(
            uid = uid,
            name = sessionPrefs.getString(KEY_NAME, "").orEmpty(),
            email = sessionPrefs.getString(KEY_EMAIL, "").orEmpty(),
            apiKey = apiKey,
            apiKeyStatus = sessionPrefs.getString(KEY_API_STATUS, "active").orEmpty().ifBlank { "active" },
            apiKeyCreatedAt = sessionPrefs.getLong(KEY_API_CREATED_AT, 0L)
        )
    }

    private fun clearPersistedSession() {
        sessionPrefs.edit().clear().apply()
    }

    companion object {
        private const val SESSION_PREFS_NAME = "medikit_session_prefs"
        private const val KEY_IS_SIGNED_IN = "is_signed_in"
        private const val KEY_UID = "uid"
        private const val KEY_NAME = "name"
        private const val KEY_EMAIL = "email"
        private const val KEY_API_KEY = "api_key"
        private const val KEY_API_STATUS = "api_status"
        private const val KEY_API_CREATED_AT = "api_created_at"
        private const val KEY_DEVICE_ID = "device_id"

        fun isValidHhMm(value: String): Boolean {
            val parts = value.trim().split(":")
            if (parts.size != 2) return false
            val h = parts[0].toIntOrNull() ?: return false
            val m = parts[1].toIntOrNull() ?: return false
            return h in 0..23 && m in 0..59
        }

        fun isValidDateYmd(value: String): Boolean {
            return Regex("""^\d{4}-\d{2}-\d{2}$""").matches(value.trim())
        }
    }
}
