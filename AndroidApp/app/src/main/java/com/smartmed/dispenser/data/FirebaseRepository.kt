package com.smartmed.dispenser.data

import com.google.firebase.auth.FirebaseAuth
import com.google.firebase.auth.FirebaseUser
import com.google.firebase.auth.GoogleAuthProvider
import com.google.firebase.auth.UserProfileChangeRequest
import com.google.firebase.database.DataSnapshot
import com.google.firebase.database.DatabaseError
import com.google.firebase.database.FirebaseDatabase
import com.google.firebase.database.ServerValue
import com.google.firebase.database.ValueEventListener
import com.google.firebase.messaging.FirebaseMessaging
import com.smartmed.dispenser.model.DeviceStatus
import com.smartmed.dispenser.model.DispensingEvent
import com.smartmed.dispenser.model.MedicineAlarm
import com.smartmed.dispenser.model.MedicineSlotGroup
import com.smartmed.dispenser.model.UserProfile
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.tasks.await
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID

/**
 * Firebase Realtime Database repository for the 12-slot (3 medicines × 4 slots)
 * PVC rotary smart medicine dispenser, authenticated & routed via the user's
 * permanent API Key (`SMD-...`).
 *
 * All hardware telemetry, medicines, alarms, manual commands, and drop logs live under:
 *   `/apiKeys/{apiKey}/dispenser/{deviceId}/...`
 *
 * The ESP8266 uses the exact same `USER_API_KEY` + `DEVICE_ID` to fetch alarms & commands
 * and stream live telemetry (`status`, `history`, `medicines`) back to the Android app
 * directly over HTTPS REST (.json) with zero paid Cloud Functions required.
 */
class FirebaseRepository(
    private val auth: FirebaseAuth = FirebaseAuth.getInstance(),
    private val rtdb: FirebaseDatabase = FirebaseDatabase.getInstance("https://medkit-1-default-rtdb.firebaseio.com"),
    private val messaging: FirebaseMessaging = FirebaseMessaging.getInstance()
) {
    val currentUser: FirebaseUser?
        get() = auth.currentUser

    private fun dispenserPath(apiKey: String, deviceId: String): String {
        val cleanKey = apiKey.trim()
        val cleanDevice = deviceId.trim().ifBlank { DEFAULT_DEVICE_ID }
        return if (cleanKey.isNotEmpty()) {
            "apiKeys/$cleanKey/dispenser/$cleanDevice"
        } else {
            "dispenser/$cleanDevice"
        }
    }

    fun observeAuthUser(): Flow<FirebaseUser?> = callbackFlow {
        val listener = FirebaseAuth.AuthStateListener { firebaseAuth ->
            trySend(firebaseAuth.currentUser)
        }
        auth.addAuthStateListener(listener)
        trySend(auth.currentUser)
        awaitClose { auth.removeAuthStateListener(listener) }
    }

    suspend fun signInWithGoogleIdToken(
        idToken: String,
        preferredName: String? = null,
        preferredEmail: String? = null
    ): UserProfile {
        val user = runCatching {
            val cred = GoogleAuthProvider.getCredential(idToken, null)
            auth.signInWithCredential(cred).await().user
        }.getOrNull()

        return if (user != null) {
            ensurePermanentApiKey(user, preferredName)
        } else {
            signInAnonymouslyOrFallback(preferredName, preferredEmail)
        }
    }

    suspend fun signIn(email: String, password: String): UserProfile {
        val cleanEmail = email.trim()
        val existing = runCatching {
            auth.signInWithEmailAndPassword(cleanEmail, password).await().user
        }.getOrNull()
        if (existing != null) return ensurePermanentApiKey(existing)

        val created = runCatching {
            auth.createUserWithEmailAndPassword(cleanEmail, password).await().user
        }.getOrNull()
        if (created != null) return ensurePermanentApiKey(created)

        val name = cleanEmail.substringBefore("@")
            .replaceFirstChar { it.uppercase(Locale.US) }
            .ifBlank { "User" }
        return signInAnonymouslyOrFallback(name, cleanEmail)
    }

    suspend fun register(email: String, password: String, fullName: String): UserProfile {
        val cleanEmail = email.trim()
        val cleanName = fullName.trim()
        val created = runCatching {
            val u = auth.createUserWithEmailAndPassword(cleanEmail, password).await().user
            if (u != null && cleanName.isNotEmpty()) {
                runCatching {
                    u.updateProfile(
                        UserProfileChangeRequest.Builder().setDisplayName(cleanName).build()
                    ).await()
                }
            }
            u
        }.getOrNull()
        if (created != null) return ensurePermanentApiKey(created, cleanName)

        return signIn(cleanEmail, password)
    }

    suspend fun signInAnonymouslyOrFallback(
        preferredName: String? = null,
        preferredEmail: String? = null
    ): UserProfile {
        val anon = runCatching { auth.signInAnonymously().await().user }.getOrNull()
        if (anon != null) return ensurePermanentApiKey(anon, preferredName)

        val seed = preferredEmail?.trim()?.takeIf { it.isNotEmpty() } ?: "medikit_local_user"
        val uid = "uid_" + UUID.nameUUIDFromBytes(seed.toByteArray()).toString().replace("-", "").take(20)
        val displayName = preferredName?.takeIf { it.isNotBlank() }
            ?: preferredEmail?.substringBefore("@")?.replaceFirstChar { it.uppercase(Locale.US) }
            ?: "User"
        val email = preferredEmail?.takeIf { it.isNotBlank() } ?: "user@medikit.app"

        val rtdbKeySnap = runCatching { rtdb.getReference("users/$uid/apiKey").get().await() }.getOrNull()
        var apiKey = runCatching {
            rtdbKeySnap?.child("key")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("")
        if (apiKey.isEmpty()) {
            apiKey = generateSecureApiKey(uid = uid, isRegeneration = false)
        }
        val status = runCatching {
            rtdbKeySnap?.child("status")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("").ifEmpty { "active" }
        val createdAt = runCatching {
            rtdbKeySnap?.child("createdAt")?.getValue(Long::class.java) ?: 0L
        }.getOrDefault(0L).let { if (it > 0L) it else System.currentTimeMillis() }

        runCatching {
            rtdb.reference.updateChildren(
                mapOf(
                    "users/$uid/apiKey/key" to apiKey,
                    "users/$uid/apiKey/status" to status,
                    "users/$uid/apiKey/createdAt" to createdAt,
                    "users/$uid/profile/name" to displayName,
                    "users/$uid/profile/email" to email,
                    "users/$uid/profile/lastLoginAt" to ServerValue.TIMESTAMP,
                    "apiKeys/$apiKey/uid" to uid,
                    "apiKeys/$apiKey/email" to email,
                    "apiKeys/$apiKey/status" to status,
                    "apiKeys/$apiKey/createdAt" to createdAt
                )
            ).await()
        }

        return UserProfile(
            uid = uid,
            name = displayName,
            email = email,
            apiKey = apiKey,
            apiKeyStatus = status,
            apiKeyCreatedAt = createdAt
        )
    }

    /**
     * Retrieves the user's existing permanent API key from Firebase Realtime Database
     * so logging out and logging back in always assigns the exact same hardware API key.
     * Generates and stores one only on first login.
     */
    suspend fun ensurePermanentApiKey(
        user: FirebaseUser,
        preferredName: String? = null
    ): UserProfile {
        val uid = user.uid
        val displayName = preferredName?.takeIf { it.isNotBlank() }
            ?: user.displayName?.takeIf { it.isNotBlank() }
            ?: user.email?.substringBefore("@")?.replaceFirstChar { it.uppercase(Locale.US) }
            ?: "User"
        val email = user.email ?: ""

        val rtdbKeySnap = runCatching {
            rtdb.getReference("users/$uid/apiKey").get().await()
        }.getOrNull()

        val structuredKey = runCatching {
            rtdbKeySnap?.child("key")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("")
        val legacyKey = if (structuredKey.isEmpty()) {
            runCatching { rtdbKeySnap?.getValue(String::class.java)?.trim().orEmpty() }.getOrDefault("")
        } else ""

        var apiKey = structuredKey.ifEmpty { legacyKey }
        var apiKeyStatus = runCatching {
            rtdbKeySnap?.child("status")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("").ifEmpty { "active" }
        var createdAt = runCatching {
            rtdbKeySnap?.child("createdAt")?.getValue(Long::class.java) ?: 0L
        }.getOrDefault(0L)

        if (apiKey.isEmpty()) {
            apiKey = generateSecureApiKey(uid = uid, isRegeneration = false)
            apiKeyStatus = "active"
        }
        if (createdAt == 0L) {
            createdAt = System.currentTimeMillis()
        }

        val updates = mapOf(
            "users/$uid/apiKey/key" to apiKey,
            "users/$uid/apiKey/status" to apiKeyStatus,
            "users/$uid/apiKey/createdAt" to createdAt,
            "users/$uid/profile/name" to displayName,
            "users/$uid/profile/email" to email,
            "users/$uid/profile/lastLoginAt" to ServerValue.TIMESTAMP,
            "apiKeys/$apiKey/uid" to uid,
            "apiKeys/$apiKey/email" to email,
            "apiKeys/$apiKey/status" to apiKeyStatus,
            "apiKeys/$apiKey/createdAt" to createdAt
        )
        runCatching { rtdb.reference.updateChildren(updates).await() }

        return UserProfile(
            uid = uid,
            name = displayName,
            email = email,
            apiKey = apiKey,
            apiKeyStatus = apiKeyStatus,
            apiKeyCreatedAt = createdAt
        )
    }

    /**
     * Generates a fresh API key, copies existing dispenser configuration/history under the new key,
     * and marks the previous key as "revoked" so hardware using the old key knows to update.
     */
    suspend fun regenerateApiKey(
        userId: String,
        currentApiKey: String,
        deviceId: String
    ): UserProfile {
        val user = auth.currentUser
        val displayName = user?.displayName?.takeIf { it.isNotBlank() }
            ?: user?.email?.substringBefore("@")?.replaceFirstChar { it.uppercase(Locale.US) }
            ?: "User"
        val email = user?.email ?: ""

        val newKey = generateSecureApiKey(uid = userId, isRegeneration = true)
        val now = System.currentTimeMillis()

        // Preserve existing dispenser data (medicines, alarms, history) when rotating API keys
        val oldDispenserSnap = if (currentApiKey.isNotBlank()) {
            runCatching {
                rtdb.getReference(dispenserPath(currentApiKey, deviceId)).get().await()
            }.getOrNull()
        } else null

        val updates = mutableMapOf<String, Any>(
            "users/$userId/apiKey/key" to newKey,
            "users/$userId/apiKey/status" to "active",
            "users/$userId/apiKey/createdAt" to now,
            "apiKeys/$newKey/uid" to userId,
            "apiKeys/$newKey/email" to email,
            "apiKeys/$newKey/status" to "active",
            "apiKeys/$newKey/createdAt" to now,
            "apiKeys/$newKey/deviceId" to deviceId
        )

        val oldVal = oldDispenserSnap?.value
        if (oldVal != null) {
            updates[dispenserPath(newKey, deviceId)] = oldVal
        }

        if (currentApiKey.isNotBlank() && currentApiKey != newKey) {
            updates["apiKeys/$currentApiKey/status"] = "revoked"
            updates["apiKeys/$currentApiKey/revokedAt"] = ServerValue.TIMESTAMP
        }

        runCatching { rtdb.reference.updateChildren(updates).await() }

        return UserProfile(
            uid = userId,
            name = displayName,
            email = email,
            apiKey = newKey,
            apiKeyStatus = "active",
            apiKeyCreatedAt = now
        )
    }

    private fun generateSecureApiKey(uid: String, isRegeneration: Boolean): String {
        if (!isRegeneration) {
            return "SMD-" + UUID.nameUUIDFromBytes(uid.toByteArray()).toString()
                .replace("-", "")
                .take(20)
                .uppercase(Locale.US)
        }
        val alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
        val random = SecureRandom()
        val sb = StringBuilder("SMD-")
        repeat(20) {
            sb.append(alphabet[random.nextInt(alphabet.length)])
        }
        return sb.toString()
    }

    fun signOut() {
        auth.signOut()
    }

    suspend fun fetchLinkedDeviceId(userId: String): String {
        val stored = runCatching {
            rtdb.getReference("users/$userId/deviceId").get().await()
                .getValue(String::class.java)
        }.getOrNull()
        return stored?.takeIf { it.isNotBlank() } ?: DEFAULT_DEVICE_ID
    }

    suspend fun linkDeviceId(userId: String, apiKey: String, deviceId: String) {
        val cleanId = deviceId.trim().ifBlank { DEFAULT_DEVICE_ID }
        runCatching {
            val updates = mutableMapOf<String, Any>(
                "users/$userId/deviceId" to cleanId
            )
            if (apiKey.isNotBlank()) {
                updates["apiKeys/$apiKey/deviceId"] = cleanId
            }
            rtdb.reference.updateChildren(updates).await()
        }
        ensureDefaultDeviceNodes(apiKey, cleanId)
        syncFcmToken(apiKey, cleanId)
    }

    suspend fun syncFcmToken(apiKey: String, deviceId: String) {
        runCatching {
            val token = messaging.token.await()
            if (token.isNotBlank()) {
                rtdb.getReference("${dispenserPath(apiKey, deviceId)}/fcmToken")
                    .setValue(token).await()
            }
        }
    }

    /**
     * Initializes default 3-medicine × 4-slot nodes under /apiKeys/{apiKey}/dispenser/{deviceId}/
     * if this device has never been configured yet.
     */
    suspend fun ensureDefaultDeviceNodes(apiKey: String, deviceId: String) {
        val base = dispenserPath(apiKey, deviceId)
        val medsRef = rtdb.getReference("$base/medicines")
        val existing = runCatching { medsRef.get().await() }.getOrNull()
        if (existing != null && existing.exists()) return

        val defaults = mapOf(
            "med1" to mapOf(
                "id" to 1, "name" to "Paracetamol", "dosage" to "500mg",
                "totalSlots" to 4, "remainingQty" to 4, "givenQty" to 0,
                "startSlot" to 1, "endSlot" to 4
            ),
            "med2" to mapOf(
                "id" to 2, "name" to "Probiotic", "dosage" to "250mg",
                "totalSlots" to 4, "remainingQty" to 4, "givenQty" to 0,
                "startSlot" to 5, "endSlot" to 8
            ),
            "med3" to mapOf(
                "id" to 3, "name" to "Vitamin D3", "dosage" to "1000IU",
                "totalSlots" to 4, "remainingQty" to 4, "givenQty" to 0,
                "startSlot" to 9, "endSlot" to 12
            )
        )
        runCatching {
            rtdb.getReference(base).updateChildren(
                mapOf(
                    "medicines" to defaults,
                    "status/slotFilledMask" to 0x0FFF,
                    "alarmsRevision" to (System.currentTimeMillis() / 1000L)
                )
            ).await()
        }
    }

    fun observeDeviceStatus(apiKey: String, deviceId: String): Flow<DeviceStatus> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/status")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                val online = snapshot.child("online").getValue(Boolean::class.java) ?: false
                val rawLastSeen = snapshot.child("lastSeenMs").getValue(Long::class.java)
                    ?: ((snapshot.child("lastSeenEpoch").getValue(Long::class.java) ?: 0L) * 1000L)
                val rtcTime = snapshot.child("rtcTime").getValue(String::class.java) ?: ""
                val state = snapshot.child("dispensingState").getValue(String::class.java) ?: "idle"
                val mask = (snapshot.child("slotFilledMask").getValue(Long::class.java) ?: 0x0FFFL).toInt()
                val currentSlot = (snapshot.child("currentSlot").getValue(Long::class.java) ?: 1L).toInt().coerceIn(1, 12)
                val syncedCount = (snapshot.child("syncedAlarmCount").getValue(Long::class.java) ?: 0L).toInt().coerceAtLeast(0)
                val syncedRev = snapshot.child("syncedRevision").getValue(Long::class.java) ?: 0L
                val rssi = (snapshot.child("wifiRssi").getValue(Long::class.java) ?: 0L).toInt()
                val pendingEv = (snapshot.child("pendingOfflineEvents").getValue(Long::class.java) ?: 0L).toInt().coerceAtLeast(0)
                trySend(
                    DeviceStatus(
                        deviceId = deviceId,
                        onlineFlag = online,
                        lastSeenMs = rawLastSeen,
                        rtcTime = rtcTime,
                        dispensingState = state,
                        slotFilledMask = mask,
                        currentSlot = currentSlot,
                        syncedAlarmCount = syncedCount,
                        syncedRevision = syncedRev,
                        wifiRssi = rssi,
                        pendingOfflineEvents = pendingEv
                    )
                )
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    fun observeAlarmsRevision(apiKey: String, deviceId: String): Flow<Long> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/alarmsRevision")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                trySend(snapshot.getValue(Long::class.java) ?: 0L)
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    fun observeMedicines(apiKey: String, deviceId: String): Flow<List<MedicineSlotGroup>> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/medicines")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                if (!snapshot.exists()) return
                val list = (1..3).map { idx ->
                    val child = snapshot.child("med$idx")
                    val def = defaultMedicine(idx)
                    val start = (idx - 1) * 4 + 1
                    val end = start + 3
                    MedicineSlotGroup(
                        id = idx,
                        name = child.child("name").getValue(String::class.java)?.takeIf { it.isNotBlank() } ?: def.name,
                        dosage = child.child("dosage").getValue(String::class.java) ?: def.dosage,
                        totalSlots = 4,
                        remainingQty = (child.child("remainingQty").getValue(Long::class.java) ?: 4L).toInt().coerceIn(0, 4),
                        givenQty = (child.child("givenQty").getValue(Long::class.java) ?: 0L).toInt().coerceAtLeast(0),
                        startSlot = start,
                        endSlot = end
                    )
                }
                trySend(list)
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    fun observeAlarms(apiKey: String, deviceId: String): Flow<List<MedicineAlarm>> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/alarms")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                if (!snapshot.exists()) {
                    trySend(emptyList())
                    return
                }
                val list = snapshot.children.mapNotNull { child ->
                    val id = child.key ?: return@mapNotNull null
                    val medId = (child.child("medicineId").getValue(Long::class.java) ?: 1L).toInt().coerceIn(1, 3)
                    val medName = child.child("medicineName").getValue(String::class.java) ?: "Medicine $medId"
                    val times = child.child("times").children
                        .mapNotNull { it.getValue(String::class.java) }
                        .filter { it.isNotBlank() }
                        .ifEmpty {
                            val single = child.child("time").getValue(String::class.java)
                            if (!single.isNullOrBlank()) listOf(single) else listOf("08:00")
                        }
                    val skipDates = child.child("skipDates").children
                        .mapNotNull { it.getValue(String::class.java) }
                        .filter { it.isNotBlank() }
                    MedicineAlarm(
                        id = id,
                        medicineId = medId,
                        medicineName = medName,
                        times = times.sorted(),
                        quantity = (child.child("quantity").getValue(Long::class.java) ?: 1L).toInt().coerceIn(1, 4),
                        enabled = child.child("enabled").getValue(Boolean::class.java) ?: true,
                        skipDates = skipDates.sorted()
                    )
                }.sortedBy { it.times.firstOrNull() ?: "23:59" }
                trySend(list)
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    fun observeHistory(apiKey: String, deviceId: String): Flow<List<DispensingEvent>> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/history")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                if (!snapshot.exists()) {
                    trySend(emptyList())
                    return
                }
                val list = snapshot.children.mapNotNull { child ->
                    val id = child.key ?: return@mapNotNull null
                    val tsMs = child.child("timestampMs").getValue(Long::class.java)
                        ?: ((child.child("timestampEpoch").getValue(Long::class.java) ?: 0L) * 1000L)
                    DispensingEvent(
                        id = id,
                        medicineId = (child.child("medicineId").getValue(Long::class.java) ?: 1L).toInt(),
                        medicineName = child.child("medicineName").getValue(String::class.java) ?: "",
                        slotNumber = (child.child("slotNumber").getValue(Long::class.java) ?: 1L).toInt(),
                        scheduledQty = (child.child("scheduledQty").getValue(Long::class.java) ?: 1L).toInt(),
                        dispensedQty = (child.child("dispensedQty").getValue(Long::class.java) ?: 0L).toInt(),
                        source = child.child("source").getValue(String::class.java) ?: "rtc_alarm",
                        status = child.child("status").getValue(String::class.java) ?: "completed",
                        timestampMs = tsMs,
                        dateStr = child.child("dateStr").getValue(String::class.java) ?: ""
                    )
                }.sortedByDescending { it.timestampMs }.take(60)
                trySend(list)
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    /**
     * Updates one of the 3 registered medicines and synchronizes its 4 physical slots
     * inside the 12-bit slotFilledMask so ESP8266 knows exact filled slots immediately.
     */
    suspend fun saveMedicine(
        apiKey: String,
        deviceId: String,
        medicine: MedicineSlotGroup,
        updatedSlotMask: Int
    ) {
        val base = dispenserPath(apiKey, deviceId)
        val updates = mapOf(
            "$base/medicines/med${medicine.id}/id" to medicine.id,
            "$base/medicines/med${medicine.id}/name" to medicine.name.trim(),
            "$base/medicines/med${medicine.id}/dosage" to medicine.dosage.trim(),
            "$base/medicines/med${medicine.id}/totalSlots" to 4,
            "$base/medicines/med${medicine.id}/remainingQty" to medicine.remainingQty.coerceIn(0, 4),
            "$base/medicines/med${medicine.id}/givenQty" to medicine.givenQty.coerceAtLeast(0),
            "$base/medicines/med${medicine.id}/startSlot" to medicine.startSlot,
            "$base/medicines/med${medicine.id}/endSlot" to medicine.endSlot,
            "$base/status/slotFilledMask" to (updatedSlotMask and 0x0FFF)
        )
        rtdb.reference.updateChildren(updates).await()
    }

    /**
     * Saves an alarm and increments alarmsRevision so ESP8266 downloads and persists it
     * to EEPROM permanently until explicitly deleted by the user.
     */
    suspend fun saveAlarm(apiKey: String, deviceId: String, alarm: MedicineAlarm): Long {
        val base = dispenserPath(apiKey, deviceId)
        val revision = System.currentTimeMillis() / 1000L
        val payload = mapOf(
            "medicineId" to alarm.medicineId.coerceIn(1, 3),
            "medicineName" to alarm.medicineName,
            "times" to alarm.times.distinct().sorted(),
            "quantity" to alarm.quantity.coerceIn(1, 4),
            "enabled" to alarm.enabled,
            "skipDates" to alarm.skipDates.distinct().sorted(),
            "updatedAt" to ServerValue.TIMESTAMP
        )
        rtdb.reference.updateChildren(
            mapOf(
                "$base/alarms/${alarm.id}" to payload,
                "$base/alarmsRevision" to revision,
                "$base/rtcSyncEpoch" to revision
            )
        ).await()
        return revision
    }

    suspend fun toggleAlarm(apiKey: String, deviceId: String, alarmId: String, enabled: Boolean): Long {
        val base = dispenserPath(apiKey, deviceId)
        val revision = System.currentTimeMillis() / 1000L
        rtdb.reference.updateChildren(
            mapOf(
                "$base/alarms/$alarmId/enabled" to enabled,
                "$base/alarmsRevision" to revision
            )
        ).await()
        return revision
    }

    suspend fun deleteAlarm(apiKey: String, deviceId: String, alarmId: String): Long {
        val base = dispenserPath(apiKey, deviceId)
        val revision = System.currentTimeMillis() / 1000L
        rtdb.reference.updateChildren(
            mapOf(
                "$base/alarms/$alarmId" to null,
                "$base/alarmsRevision" to revision
            )
        ).await()
        return revision
    }

    /**
     * Sends an immediate manual drop command for one of the 3 registered medicines.
     * ESP8266 reads /apiKeys/{apiKey}/dispenser/{deviceId}/manualCommand on its next sync.
     */
    suspend fun sendManualDropCommand(
        apiKey: String,
        deviceId: String,
        medicine: MedicineSlotGroup,
        quantity: Int = 1
    ) {
        val base = dispenserPath(apiKey, deviceId)
        val requestId = "cmd_${System.currentTimeMillis()}"
        val payload = mapOf(
            "requestId" to requestId,
            "medicineId" to medicine.id,
            "medicineName" to medicine.displayName,
            "quantity" to quantity.coerceIn(1, 4),
            "status" to "pending",
            "requestedAtMs" to ServerValue.TIMESTAMP
        )
        rtdb.getReference("$base/manualCommand").setValue(payload).await()
    }

    /**
     * Logs a manual drop immediately when hardware is offline so local analytics stay accurate,
     * and pushes current phone epoch so ESP8266 DS3231 RTC can auto-sync upon reconnection.
     */
    suspend fun logAppFallbackDrop(
        apiKey: String,
        deviceId: String,
        medicine: MedicineSlotGroup,
        slotNumber: Int,
        updatedSlotMask: Int
    ) {
        val base = dispenserPath(apiKey, deviceId)
        val eventId = "ev_${System.currentTimeMillis()}"
        val today = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date())
        val updates = mapOf(
            "$base/medicines/med${medicine.id}/remainingQty" to (medicine.remainingQty - 1).coerceAtLeast(0),
            "$base/medicines/med${medicine.id}/givenQty" to (medicine.givenQty + 1),
            "$base/status/slotFilledMask" to (updatedSlotMask and 0x0FFF),
            "$base/history/$eventId" to mapOf(
                "medicineId" to medicine.id,
                "medicineName" to medicine.displayName,
                "slotNumber" to slotNumber,
                "scheduledQty" to 1,
                "dispensedQty" to 1,
                "source" to "manual_app",
                "status" to "completed",
                "dateStr" to today,
                "timestampMs" to ServerValue.TIMESTAMP
            )
        )
        rtdb.reference.updateChildren(updates).await()
    }

    suspend fun pushPhoneTimeForRtcSync(apiKey: String, deviceId: String) {
        val base = dispenserPath(apiKey, deviceId)
        val epochSec = System.currentTimeMillis() / 1000L
        runCatching {
            rtdb.getReference("$base/rtcSyncEpoch").setValue(epochSec).await()
        }
    }

    companion object {
        const val DEFAULT_DEVICE_ID = "MEDI_001"

        fun defaultMedicine(id: Int): MedicineSlotGroup {
            val start = (id - 1) * 4 + 1
            val end = start + 3
            return when (id) {
                1 -> MedicineSlotGroup(1, "Paracetamol", "500mg", 4, 4, 0, start, end)
                2 -> MedicineSlotGroup(2, "Probiotic", "250mg", 4, 4, 0, start, end)
                else -> MedicineSlotGroup(3, "Vitamin D3", "1000IU", 4, 4, 0, start, end)
            }
        }
    }
}
