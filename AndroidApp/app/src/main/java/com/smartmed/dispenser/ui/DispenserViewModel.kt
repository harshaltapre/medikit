package com.smartmed.dispenser.ui

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.smartmed.dispenser.data.FirebaseRepository
import com.smartmed.dispenser.model.DeviceStatus
import com.smartmed.dispenser.model.DispenserAnalytics
import com.smartmed.dispenser.model.DispensingEvent
import com.smartmed.dispenser.model.MedicineAlarm
import com.smartmed.dispenser.model.MedicineSlotGroup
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
    val alarmsRevision: Long = 0L,
    val medicines: List<MedicineSlotGroup> = listOf(
        FirebaseRepository.defaultMedicine(1),
        FirebaseRepository.defaultMedicine(2),
        FirebaseRepository.defaultMedicine(3)
    ),
    val alarms: List<MedicineAlarm> = emptyList(),
    val history: List<DispensingEvent> = emptyList(),
    val analytics: DispenserAnalytics = DispenserAnalytics(),
    val isLoading: Boolean = false,
    val statusMessage: String? = null,
    val errorMessage: String? = null
) {
    /**
     * True when the ESP8266 has confirmed receipt of the latest alarm revision in EEPROM.
     */
    val isEspAlarmSynced: Boolean
        get() = alarmsRevision > 0L && deviceStatus.syncedRevision >= alarmsRevision
}

class DispenserViewModel(
    application: Application
) : AndroidViewModel(application) {

    private val repository = FirebaseRepository()
    private val _uiState = MutableStateFlow(DispenserUiState())
    val uiState: StateFlow<DispenserUiState> = _uiState.asStateFlow()

    private var deviceObserversJob: Job? = null
    private var heartbeatWatchdogJob: Job? = null
    private var manualFallbackSignedIn: Boolean = false
    private var wasHardwareOnline: Boolean = false
    private var offlineNotifiedForSession: Boolean = false

    init {
        viewModelScope.launch {
            repository.observeAuthUser().collect { user ->
                if (user == null) {
                    if (!manualFallbackSignedIn) {
                        stopObservers()
                        _uiState.value = DispenserUiState(isSignedIn = false)
                    }
                } else {
                    manualFallbackSignedIn = false
                    _uiState.update {
                        it.copy(
                            isSignedIn = true,
                            userId = user.uid,
                            userName = user.displayName.orEmpty(),
                            userEmail = user.email.orEmpty(),
                            isLoading = true
                        )
                    }
                    val profile = runCatching { repository.ensurePermanentApiKey(user) }.getOrNull()
                    if (profile != null) {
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

        deviceObserversJob = viewModelScope.launch {
            launch { repository.syncFcmToken(apiKey, deviceId) }

            launch {
                repository.observeDeviceStatus(apiKey, deviceId).collect { status ->
                    val onlineNow = status.isOnline
                    if (onlineNow) {
                        wasHardwareOnline = true
                        offlineNotifiedForSession = false
                    } else if (wasHardwareOnline && !offlineNotifiedForSession) {
                        offlineNotifiedForSession = true
                        AlarmScheduler.notifyDispenserOffline(getApplication(), deviceId)
                    }
                    _uiState.update { it.copy(deviceStatus = status) }
                }
            }

            launch {
                repository.observeAlarmsRevision(apiKey, deviceId).collect { rev ->
                    _uiState.update { it.copy(alarmsRevision = rev) }
                }
            }

            launch {
                repository.observeMedicines(apiKey, deviceId).collect { meds ->
                    _uiState.update { cur ->
                        cur.copy(
                            medicines = meds,
                            analytics = computeAnalytics(meds, cur.history)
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
                            analytics = computeAnalytics(cur.medicines, events)
                        )
                    }
                }
            }
        }

        // Periodic heartbeat watchdog so a silent Wi-Fi drop on ESP8266 alerts the user promptly
        heartbeatWatchdogJob = viewModelScope.launch {
            while (isActive) {
                delay(30_000L)
                val status = _uiState.value.deviceStatus
                if (wasHardwareOnline && !status.isOnline && !offlineNotifiedForSession) {
                    offlineNotifiedForSession = true
                    AlarmScheduler.notifyDispenserOffline(getApplication(), deviceId)
                    _uiState.update {
                        it.copy(
                            deviceStatus = status.copy(onlineFlag = false),
                            statusMessage = "Dispenser offline — ESP8266 RTC & phone alarms remain active"
                        )
                    }
                }
            }
        }
    }

    private fun computeAnalytics(
        medicines: List<MedicineSlotGroup>,
        history: List<DispensingEvent>
    ): DispenserAnalytics {
        val totalRemaining = medicines.sumOf { it.remainingQty.coerceIn(0, 4) }
        val totalGivenFromMeds = medicines.sumOf { it.givenQty.coerceAtLeast(0) }
        val totalGivenFromHistory = history.sumOf { it.dispensedQty.coerceAtLeast(0) }
        val totalGiven = maxOf(totalGivenFromMeds, totalGivenFromHistory)
        val completed = history.count {
            it.status.equals("completed", ignoreCase = true) ||
                it.status.equals("partial", ignoreCase = true)
        }
        val failed = history.count { it.status.equals("failed", ignoreCase = true) }
        return DispenserAnalytics(
            totalGiven = totalGiven,
            totalRemaining = totalRemaining,
            totalCapacity = 12,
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
        launchAction(reason) {
            val profile = repository.signInAnonymouslyOrFallback(accountName, accountEmail)
            manualFallbackSignedIn = true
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

    fun signIn(email: String, password: String) {
        launchAction("Signed in — API key synced") {
            val profile = repository.signIn(email, password)
            manualFallbackSignedIn = true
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

    fun regenerateApiKey() {
        val state = _uiState.value
        if (state.userId.isBlank()) return
        launchAction("API key regenerated — update USER_API_KEY on ESP8266") {
            val updated = repository.regenerateApiKey(
                userId = state.userId,
                currentApiKey = state.apiKey,
                deviceId = state.deviceId
            )
            _uiState.update {
                it.copy(
                    apiKey = updated.apiKey,
                    apiKeyStatus = updated.apiKeyStatus,
                    apiKeyCreatedAt = updated.apiKeyCreatedAt
                )
            }
            startDeviceObservers(updated.apiKey, state.deviceId)
        }
    }

    fun signOut() {
        manualFallbackSignedIn = false
        stopObservers()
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
                    showStatusMessage("Phone timestamp sent to ${state.deviceId} for DS3231 RTC sync")
                }
                .onFailure {
                    showError("Could not send RTC timestamp right now")
                }
        }
    }

    /**
     * Saves one of the 3 registered medicines (name, dosage, loaded slot quantity 0..4)
     * and updates its 4 assigned bits in the 12-slot wheel bitmask.
     */
    fun saveMedicine(medicineId: Int, name: String, dosage: String, loadedQty: Int) {
        val safeQty = loadedQty.coerceIn(0, 4)
        val cleanName = name.trim().ifBlank { "Medicine $medicineId" }
        val cleanDosage = dosage.trim()
        val state = _uiState.value
        val devId = state.deviceId
        val apiKey = state.apiKey

        val updatedMask = rebuildSlotMaskForMedicine(
            currentMask = state.deviceStatus.slotFilledMask,
            medicineId = medicineId,
            loadedQty = safeQty
        )

        var updatedMedicine = FirebaseRepository.defaultMedicine(medicineId)
        _uiState.update { cur ->
            val newMeds = cur.medicines.map { m ->
                if (m.id == medicineId) {
                    val edited = m.copy(
                        name = cleanName,
                        dosage = cleanDosage,
                        remainingQty = safeQty
                    )
                    updatedMedicine = edited
                    edited
                } else m
            }
            val newAlarms = cur.alarms.map { a ->
                if (a.medicineId == medicineId) a.copy(medicineName = cleanName) else a
            }
            cur.copy(
                medicines = newMeds,
                alarms = newAlarms,
                deviceStatus = cur.deviceStatus.copy(slotFilledMask = updatedMask),
                analytics = computeAnalytics(newMeds, cur.history),
                statusMessage = "Saved $cleanName ($safeQty/4 slots loaded)"
            )
        }

        viewModelScope.launch {
            runCatching { repository.saveMedicine(apiKey, devId, updatedMedicine, updatedMask) }
                .onFailure { showError("Saved locally (offline); will sync when online.") }
        }
    }

    /**
     * Adds an alarm linked strictly to one of the 3 registered medicines,
     * with multiple trigger times and optional skip dates ("YYYY-MM-DD").
     * Syncs immediately to Android AlarmManager AND Firebase RTDB so ESP8266 stores
     * it permanently in EEPROM until explicitly deleted by the user.
     */
    fun saveAlarm(
        medicineId: Int,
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
        val med = state.medicines.firstOrNull { it.id == medicineId }
            ?: FirebaseRepository.defaultMedicine(medicineId)
        val safeQty = quantity.coerceIn(1, 4)
        val validSkips = skipDates.map { it.trim() }.filter { isValidDateYmd(it) }.distinct().sorted()
        val devId = state.deviceId
        val apiKey = state.apiKey

        val newAlarm = MedicineAlarm(
            id = "alm_" + UUID.randomUUID().toString().take(8),
            medicineId = medicineId,
            medicineName = med.displayName,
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
                statusMessage = "Alarm synced for ${med.displayName} — ESP8266 will retain it on RTC"
            )
        }

        viewModelScope.launch {
            runCatching { repository.saveAlarm(apiKey, devId, newAlarm) }
                .onSuccess { rev -> _uiState.update { it.copy(alarmsRevision = rev) } }
                .onFailure { showError("Local phone alarm active; ESP sync queued until online.") }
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
     * Dispenses 1 (or requested quantity) pill of a selected medicine immediately.
     * Sends manualCommand over API-key scoped RTDB when hardware is online, or logs fallback drop.
     */
    fun dropMedicineNow(medicineId: Int, quantity: Int = 1) {
        val state = _uiState.value
        val med = state.medicines.firstOrNull { it.id == medicineId } ?: return
        if (med.remainingQty <= 0) {
            showError("${med.displayName} has 0 pills left. Reload slots first.")
            return
        }

        val dropQty = quantity.coerceIn(1, med.remainingQty)
        val devId = state.deviceId
        val apiKey = state.apiKey
        val online = state.deviceStatus.isOnline

        var mask = state.deviceStatus.slotFilledMask
        var droppedSlot = med.startSlot
        var cleared = 0
        for (slot in med.startSlot..med.endSlot) {
            val bit = 1 shl (slot - 1)
            if ((mask and bit) != 0 && cleared < dropQty) {
                if (cleared == 0) droppedSlot = slot
                mask = mask and bit.inv()
                cleared++
            }
        }
        if (cleared < dropQty) {
            val newRem = (med.remainingQty - dropQty).coerceAtLeast(0)
            mask = rebuildSlotMaskForMedicine(mask, medicineId, newRem)
        }

        if (!online) {
            val nowMs = System.currentTimeMillis()
            val event = DispensingEvent(
                id = "evt_$nowMs",
                medicineId = med.id,
                medicineName = med.displayName,
                slotNumber = droppedSlot,
                scheduledQty = dropQty,
                dispensedQty = dropQty,
                source = "manual_app",
                status = "completed",
                timestampMs = nowMs,
                dateStr = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date(nowMs))
            )
            _uiState.update { cur ->
                val newMeds = cur.medicines.map {
                    if (it.id == med.id) {
                        it.copy(
                            remainingQty = (it.remainingQty - dropQty).coerceAtLeast(0),
                            givenQty = it.givenQty + dropQty
                        )
                    } else it
                }
                val newHistory = listOf(event) + cur.history
                cur.copy(
                    medicines = newMeds,
                    history = newHistory,
                    deviceStatus = cur.deviceStatus.copy(slotFilledMask = mask),
                    analytics = computeAnalytics(newMeds, newHistory),
                    statusMessage = "Recorded manual drop: ${med.displayName} (Slot $droppedSlot) — device offline"
                )
            }
            viewModelScope.launch {
                runCatching {
                    repository.logAppFallbackDrop(apiKey, devId, med, droppedSlot, mask)
                }
            }
        } else {
            _uiState.update {
                it.copy(statusMessage = "Drop command sent via API key to $devId for ${med.displayName}...")
            }
            viewModelScope.launch {
                runCatching {
                    repository.sendManualDropCommand(apiKey, devId, med, dropQty)
                }.onFailure {
                    showError("Failed to send manual drop command.")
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

    private fun rebuildSlotMaskForMedicine(currentMask: Int, medicineId: Int, loadedQty: Int): Int {
        val startIdx = (medicineId - 1) * 4
        var mask = currentMask and 0x0FFF
        for (offset in 0 until 4) {
            val bit = 1 shl (startIdx + offset)
            mask = if (offset < loadedQty) (mask or bit) else (mask and bit.inv())
        }
        return mask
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

    companion object {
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
