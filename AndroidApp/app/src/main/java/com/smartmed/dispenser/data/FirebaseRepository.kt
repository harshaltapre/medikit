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
import com.smartmed.dispenser.model.DispenserSlot
import com.smartmed.dispenser.model.DispensingEvent
import com.smartmed.dispenser.model.MedicineAlarm
import com.smartmed.dispenser.model.UserProfile
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.withContext
import kotlinx.coroutines.tasks.await
import java.net.HttpURLConnection
import java.net.URLEncoder
import java.net.URL
import java.security.MessageDigest
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.UUID

/**
 * Firebase Realtime Database repository for the 8-slot customizable rotary
 * smart medicine dispenser, authenticated & routed via the user's permanent
 * API Key (`SMD-...`).
 *
 * All hardware telemetry, custom slot assignments, alarms, manual commands,
 * and drop logs live under:
 *   `/apiKeys/{apiKey}/dispenser/{deviceId}/...`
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
        val credential = GoogleAuthProvider.getCredential(idToken, null)
        val user = auth.signInWithCredential(credential).await().user
            ?: error("Firebase returned no authenticated Google user")
        return ensurePermanentApiKey(user, preferredName, preferredEmail)
    }

    suspend fun signIn(email: String, password: String): UserProfile {
        val cleanEmail = email.trim().lowercase(Locale.US)
        val existingAttempt = runCatching {
            auth.signInWithEmailAndPassword(cleanEmail, password).await().user
        }
        val existing = existingAttempt.getOrNull()
        if (existing != null) return ensurePermanentApiKey(existing, preferredEmail = cleanEmail)

        val createdAttempt = runCatching {
            auth.createUserWithEmailAndPassword(cleanEmail, password).await().user
        }
        val created = createdAttempt.getOrNull()
        if (created != null) return ensurePermanentApiKey(created, preferredEmail = cleanEmail)

        throw createdAttempt.exceptionOrNull()
            ?: existingAttempt.exceptionOrNull()
            ?: IllegalStateException("Firebase email authentication failed")
    }

    suspend fun register(email: String, password: String, fullName: String): UserProfile {
        val cleanEmail = email.trim().lowercase(Locale.US)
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
        if (created != null) return ensurePermanentApiKey(created, cleanName, cleanEmail)

        throw IllegalStateException("Firebase account creation failed")
    }

    suspend fun signInAnonymouslyOrFallback(
        preferredName: String? = null,
        preferredEmail: String? = null
    ): UserProfile {
        throw IllegalStateException("Anonymous or fabricated profiles are disabled. Authenticate with Firebase first.")
    }

    suspend fun ensurePermanentApiKey(
        user: FirebaseUser,
        preferredName: String? = null,
        preferredEmail: String? = null
    ): UserProfile {
        val uid = user.uid
        val email = (preferredEmail?.takeIf { it.isNotBlank() } ?: user.email.orEmpty())
            .trim()
            .lowercase(Locale.US)

        val storedProfileName = runCatching {
            rtdb.getReference("users/$uid/profile/name").get().await().getValue(String::class.java)
        }.getOrNull()?.trim().orEmpty()

        val displayName = preferredName?.takeIf { it.isNotBlank() }
            ?: user.displayName?.takeIf { it.isNotBlank() }
            ?: storedProfileName.takeIf { it.isNotBlank() }
            ?: displayNameFromEmail(email)

        return resolveOrCreateEmailApiKey(uid = uid, displayName = displayName, email = email)
    }

    private suspend fun resolveOrCreateEmailApiKey(
        uid: String,
        displayName: String,
        email: String
    ): UserProfile {
        val normEmail = email.trim().lowercase(Locale.US)
        val eHash = if (normEmail.isNotBlank()) emailHash(normEmail) else ""

        val emailSnap = if (eHash.isNotEmpty()) {
            runCatching { rtdb.getReference("emailKeys/$eHash").get().await() }.getOrNull()
        } else null

        val rtdbKeySnap = if (eHash.isEmpty()) {
            runCatching { rtdb.getReference("users/$uid/apiKey").get().await() }.getOrNull()
        } else null

        val emailBoundKey = runCatching {
            emailSnap?.child("apiKey")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("")
        val structuredKey = runCatching {
            rtdbKeySnap?.child("key")?.getValue(String::class.java)?.trim().orEmpty()
        }.getOrDefault("")
        val legacyKey = if (structuredKey.isEmpty()) {
            runCatching { rtdbKeySnap?.getValue(String::class.java)?.trim().orEmpty() }.getOrDefault("")
        } else ""

        // Email is the identity boundary. Never reuse a UID-bound or legacy
        // key when a real email is available; different emails must resolve to
        // different permanent keys.
        var apiKey = if (normEmail.isNotBlank()) emailBoundKey else structuredKey.ifEmpty { legacyKey }
        var apiKeyStatus = runCatching {
            emailSnap?.child("status")?.getValue(String::class.java)?.trim()
                ?: rtdbKeySnap?.child("status")?.getValue(String::class.java)?.trim()
                ?: ""
        }.getOrDefault("").ifEmpty { "active" }

        var createdAt = runCatching {
            emailSnap?.child("createdAt")?.getValue(Long::class.java)
                ?: rtdbKeySnap?.child("createdAt")?.getValue(Long::class.java)
                ?: 0L
        }.getOrDefault(0L)

        if (apiKey.isEmpty()) {
            val keySeed = normEmail.ifBlank { uid }
            apiKey = generateSecureApiKey(uid = keySeed, isRegeneration = false)
            apiKeyStatus = "active"
        }
        if (createdAt == 0L) {
            createdAt = System.currentTimeMillis()
        }

        val updates = mutableMapOf<String, Any>(
            "users/$uid/apiKey/key" to apiKey,
            "users/$uid/apiKey/status" to apiKeyStatus,
            "users/$uid/apiKey/createdAt" to createdAt,
            "users/$uid/profile/name" to displayName,
            "users/$uid/profile/email" to normEmail,
            "users/$uid/profile/lastLoginAt" to ServerValue.TIMESTAMP,
            "apiKeys/$apiKey/uid" to uid,
            "apiKeys/$apiKey/email" to normEmail,
            "apiKeys/$apiKey/status" to apiKeyStatus,
            "apiKeys/$apiKey/createdAt" to createdAt
        )
        if (eHash.isNotEmpty()) {
            updates["emailKeys/$eHash/apiKey"] = apiKey
            updates["emailKeys/$eHash/email"] = normEmail
            updates["emailKeys/$eHash/uid"] = uid
            updates["emailKeys/$eHash/status"] = apiKeyStatus
            updates["emailKeys/$eHash/createdAt"] = createdAt
        }
        runCatching { rtdb.reference.updateChildren(updates).await() }

        return UserProfile(
            uid = uid,
            name = displayName,
            email = normEmail,
            apiKey = apiKey,
            apiKeyStatus = apiKeyStatus,
            apiKeyCreatedAt = createdAt
        )
    }

    private fun emailHash(email: String): String {
        val digest = MessageDigest.getInstance("SHA-256")
            .digest(email.trim().lowercase(Locale.US).toByteArray())
        return digest.joinToString("") { "%02x".format(it) }.take(24)
    }

    private fun displayNameFromEmail(email: String): String {
        val local = email.trim().substringBefore("@")
        if (local.isBlank()) return "User"
        return local.split('.', '_', '-')
            .filter { it.isNotBlank() }
            .joinToString(" ") { part ->
                part.replaceFirstChar { it.uppercase(Locale.US) }
            }
            .ifBlank { "User" }
    }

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
            "apiKeys/$newKey/deviceId" to deviceId,
            "pairing/$deviceId/apiKey" to newKey,
            "pairing/$deviceId/updatedAt" to ServerValue.TIMESTAMP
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

    suspend fun publishPairingKey(apiKey: String, deviceId: String) {
        val cleanKey = apiKey.trim()
        val cleanId = deviceId.trim().ifBlank { DEFAULT_DEVICE_ID }
        if (cleanKey.isBlank()) return
        runCatching {
            rtdb.getReference("pairing/$cleanId").setValue(
                mapOf(
                    "apiKey" to cleanKey,
                    "updatedAt" to ServerValue.TIMESTAMP
                )
            ).await()
        }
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
        publishPairingKey(apiKey, cleanId)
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
     * Initializes the 8 customizable slot nodes (`slot1`..`slot8`) under
     * `/apiKeys/{apiKey}/dispenser/{deviceId}/slots` if not already present.
     */
    suspend fun ensureDefaultDeviceNodes(apiKey: String, deviceId: String) {
        publishPairingKey(apiKey, deviceId)
        val base = dispenserPath(apiKey, deviceId)
        val slotsRef = rtdb.getReference("$base/slots")
        val existing = runCatching { slotsRef.get().await() }.getOrNull()
        if (existing != null && existing.exists()) return

        val defaults = defaultSlots().associate { slot ->
            "slot${slot.slotNumber}" to mapOf(
                "slotNumber" to slot.slotNumber,
                "name" to slot.name,
                "dosage" to slot.dosage,
                "filled" to slot.filled,
                "givenQty" to slot.givenQty
            )
        }
        val rev = System.currentTimeMillis() / 1000L
        runCatching {
            rtdb.getReference(base).updateChildren(
                mapOf(
                    "slots" to defaults,
                    "slotsRevision" to rev,
                    "status/slotFilledMask" to computeSlotMask(defaultSlots()),
                    "alarmsRevision" to rev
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
                val mask = (snapshot.child("slotFilledMask").getValue(Long::class.java) ?: 0x07L).toInt() and 0xFF
                val currentSlot = (snapshot.child("currentSlot").getValue(Long::class.java) ?: 1L)
                    .toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS)
                val wheelAngleDeg = (snapshot.child("wheelAngleDeg").getValue(Long::class.java) ?: 0L)
                    .toInt().coerceIn(0, 359)
                val previousSlot = (snapshot.child("previousSlot").getValue(Long::class.java) ?: currentSlot.toLong())
                    .toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS)
                val targetSlot = (snapshot.child("targetSlot").getValue(Long::class.java) ?: currentSlot.toLong())
                    .toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS)
                val totalSlots = (snapshot.child("totalSlots").getValue(Long::class.java) ?: DeviceStatus.TOTAL_SLOTS.toLong())
                    .toInt().coerceAtLeast(1)
                val syncedCount = (snapshot.child("syncedAlarmCount").getValue(Long::class.java) ?: 0L)
                    .toInt().coerceAtLeast(0)
                val syncedRev = snapshot.child("syncedRevision").getValue(Long::class.java) ?: 0L
                val syncedSlotsRev = snapshot.child("slotsRevision").getValue(Long::class.java) ?: 0L
                val rssi = (snapshot.child("wifiRssi").getValue(Long::class.java) ?: 0L).toInt()
                val localIp = snapshot.child("localIp").getValue(String::class.java).orEmpty().trim()
                val pendingEv = (snapshot.child("pendingOfflineEvents").getValue(Long::class.java) ?: 0L)
                    .toInt().coerceAtLeast(0)
                trySend(
                    DeviceStatus(
                        deviceId = deviceId,
                        onlineFlag = online,
                        lastSeenMs = rawLastSeen,
                        rtcTime = rtcTime,
                        dispensingState = state,
                        slotFilledMask = mask,
                        currentSlot = currentSlot,
                        previousSlot = previousSlot,
                        targetSlot = targetSlot,
                        wheelAngleDeg = wheelAngleDeg,
                        totalSlots = totalSlots,
                        syncedAlarmCount = syncedCount,
                        syncedRevision = syncedRev,
                        syncedSlotsRevision = syncedSlotsRev,
                        wifiRssi = rssi,
                        localIp = localIp,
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

    fun observeSlotsRevision(apiKey: String, deviceId: String): Flow<Long> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/slotsRevision")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                trySend(snapshot.getValue(Long::class.java) ?: 0L)
            }

            override fun onCancelled(error: DatabaseError) {}
        }
        runCatching { ref.addValueEventListener(listener) }
        awaitClose { runCatching { ref.removeEventListener(listener) } }
    }

    fun observeSlots(apiKey: String, deviceId: String): Flow<List<DispenserSlot>> = callbackFlow {
        val ref = rtdb.getReference("${dispenserPath(apiKey, deviceId)}/slots")
        val listener = object : ValueEventListener {
            override fun onDataChange(snapshot: DataSnapshot) {
                if (!snapshot.exists()) return
                val list = (1..DeviceStatus.TOTAL_SLOTS).map { slotNum ->
                    val child = snapshot.child("slot$slotNum")
                    val def = defaultSlot(slotNum)
                    DispenserSlot(
                        slotNumber = slotNum,
                        name = child.child("name").getValue(String::class.java) ?: def.name,
                        dosage = child.child("dosage").getValue(String::class.java) ?: def.dosage,
                        filled = child.child("filled").getValue(Boolean::class.java) ?: def.filled,
                        givenQty = (child.child("givenQty").getValue(Long::class.java) ?: 0L).toInt().coerceAtLeast(0)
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
                    val slotNum = (child.child("slotNumber").getValue(Long::class.java)
                        ?: child.child("medicineId").getValue(Long::class.java)
                        ?: 1L).toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS)
                    val medName = child.child("medicineName").getValue(String::class.java) ?: "Slot $slotNum"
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
                        slotNumber = slotNum,
                        medicineName = medName,
                        times = times.sorted(),
                        quantity = (child.child("quantity").getValue(Long::class.java) ?: 1L)
                            .toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS),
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
                        slotNumber = (child.child("slotNumber").getValue(Long::class.java) ?: 1L)
                            .toInt().coerceIn(1, DeviceStatus.TOTAL_SLOTS),
                        medicineName = child.child("medicineName").getValue(String::class.java) ?: "",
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
     * Updates a single compartment (Slot 1..8) and bumps slotsRevision so the ESP8266
     * permanently stores the new medicine name, dosage, and loaded state in EEPROM.
     */
    suspend fun saveSlot(
        apiKey: String,
        deviceId: String,
        slot: DispenserSlot,
        updatedMask: Int
    ): Long {
        val base = dispenserPath(apiKey, deviceId)
        val rev = System.currentTimeMillis() / 1000L
        val updates = mapOf(
            "$base/slots/slot${slot.slotNumber}/slotNumber" to slot.slotNumber,
            "$base/slots/slot${slot.slotNumber}/name" to slot.name.trim(),
            "$base/slots/slot${slot.slotNumber}/dosage" to slot.dosage.trim(),
            "$base/slots/slot${slot.slotNumber}/filled" to slot.filled,
            "$base/slots/slot${slot.slotNumber}/givenQty" to slot.givenQty.coerceAtLeast(0),
            "$base/slotsRevision" to rev,
            "$base/status/slotFilledMask" to (updatedMask and 0xFF)
        )
        rtdb.reference.updateChildren(updates).await()
        return rev
    }

    /**
     * Marks all 8 physical slots as loaded in one atomic write and bumps slotsRevision.
     */
    suspend fun setAllSlotsFilled(
        apiKey: String,
        deviceId: String,
        slots: List<DispenserSlot>,
        filled: Boolean
    ): Long {
        val base = dispenserPath(apiKey, deviceId)
        val rev = System.currentTimeMillis() / 1000L
        val updates = mutableMapOf<String, Any>(
            "$base/slotsRevision" to rev,
            "$base/status/slotFilledMask" to (if (filled) 0xFF else 0x00)
        )
        slots.forEach { slot ->
            updates["$base/slots/slot${slot.slotNumber}/filled"] = filled
        }
        rtdb.reference.updateChildren(updates).await()
        return rev
    }

    suspend fun saveAlarm(apiKey: String, deviceId: String, alarm: MedicineAlarm): Long {
        val base = dispenserPath(apiKey, deviceId)
        val nowMs = System.currentTimeMillis()
        val revision = nowMs / 1000L
        val tzOffsetSec = TimeZone.getDefault().getOffset(nowMs) / 1000
        val payload = mapOf(
            "slotNumber" to alarm.slotNumber.coerceIn(1, DeviceStatus.TOTAL_SLOTS),
            "medicineName" to alarm.medicineName,
            "times" to alarm.times.distinct().sorted(),
            "quantity" to alarm.quantity.coerceIn(1, DeviceStatus.TOTAL_SLOTS),
            "enabled" to alarm.enabled,
            "skipDates" to alarm.skipDates.distinct().sorted(),
            "updatedAt" to ServerValue.TIMESTAMP
        )
        rtdb.reference.updateChildren(
            mapOf(
                "$base/alarms/${alarm.id}" to payload,
                "$base/alarmsRevision" to revision,
                "$base/rtcSyncEpoch" to revision,
                "$base/tzOffsetSec" to tzOffsetSec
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
     * Sends an immediate manual drop command for a specific physical slot (1..8).
     * ESP8266 reads /manualCommand on its next 5s sync and rotates right to that slot.
     */
    suspend fun sendManualDropCommand(
        apiKey: String,
        deviceId: String,
        slot: DispenserSlot,
        quantity: Int = 1
    ) {
        val base = dispenserPath(apiKey, deviceId)
        val requestId = "cmd_${System.currentTimeMillis()}"
        val payload = mapOf(
            "requestId" to requestId,
            "slotNumber" to slot.slotNumber.coerceIn(1, DeviceStatus.TOTAL_SLOTS),
            "medicineName" to slot.displayName,
            "quantity" to quantity.coerceIn(1, DeviceStatus.TOTAL_SLOTS),
            "status" to "pending",
            "requestedAtMs" to ServerValue.TIMESTAMP
        )
        rtdb.getReference("$base/manualCommand").setValue(payload).await()
    }

    /** Sends the command directly to the ESP8266 when both devices share Wi-Fi. */
    suspend fun sendLocalDropCommand(
        localIp: String,
        apiKey: String,
        slot: DispenserSlot,
        quantity: Int = 1
    ): Boolean = withContext(Dispatchers.IO) {
        val safeIp = localIp.trim()
        if (safeIp.isBlank() || safeIp.contains('/') || safeIp.contains(':')) return@withContext false
        val requestId = "cmd_${System.currentTimeMillis()}"
        val url = URL(
            "http://$safeIp/drop?slot=${slot.slotNumber}" +
                "&qty=${quantity.coerceIn(1, DeviceStatus.TOTAL_SLOTS)}" +
                "&key=${URLEncoder.encode(apiKey.trim(), Charsets.UTF_8.name())}" +
                "&reqId=$requestId"
        )
        val connection = (url.openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = 350
            readTimeout = 650
            useCaches = false
        }
        try {
            connection.responseCode in 200..299
        } finally {
            connection.disconnect()
        }
    }

    /**
     * Records a local drop when hardware is offline so analytics stay consistent.
     */
    suspend fun logAppFallbackDrop(
        apiKey: String,
        deviceId: String,
        slot: DispenserSlot,
        updatedSlotMask: Int
    ) {
        val base = dispenserPath(apiKey, deviceId)
        val eventId = "ev_${System.currentTimeMillis()}"
        val today = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date())
        val rev = System.currentTimeMillis() / 1000L
        val updates = mapOf(
            "$base/slots/slot${slot.slotNumber}/filled" to false,
            "$base/slots/slot${slot.slotNumber}/givenQty" to (slot.givenQty + 1),
            "$base/slotsRevision" to rev,
            "$base/status/slotFilledMask" to (updatedSlotMask and 0xFF),
            "$base/history/$eventId" to mapOf(
                "slotNumber" to slot.slotNumber,
                "medicineName" to slot.displayName,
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

    /**
     * Pushes UTC epoch seconds AND the phone's local timezone offset so the
     * DS3231 RTC keeps accurate local wall-clock time (e.g. IST UTC+05:30).
     */
    suspend fun pushPhoneTimeForRtcSync(apiKey: String, deviceId: String) {
        val base = dispenserPath(apiKey, deviceId)
        val nowMs = System.currentTimeMillis()
        val epochSec = nowMs / 1000L
        val tzOffsetSec = TimeZone.getDefault().getOffset(nowMs) / 1000
        runCatching {
            rtdb.getReference(base).updateChildren(
                mapOf(
                    "rtcSyncEpoch" to epochSec,
                    "tzOffsetSec" to tzOffsetSec
                )
            ).await()
        }
    }

    companion object {
        const val DEFAULT_DEVICE_ID = "MEDI_001"

        fun defaultSlot(slotNumber: Int): DispenserSlot = when (slotNumber) {
            1 -> DispenserSlot(1, "Paracetamol", "500mg", filled = true, givenQty = 0)
            2 -> DispenserSlot(2, "Probiotic", "250mg", filled = true, givenQty = 0)
            3 -> DispenserSlot(3, "Vitamin D3", "1000IU", filled = true, givenQty = 0)
            else -> DispenserSlot(slotNumber, "", "", filled = false, givenQty = 0)
        }

        fun defaultSlots(): List<DispenserSlot> = (1..DeviceStatus.TOTAL_SLOTS).map { defaultSlot(it) }

        fun computeSlotMask(slots: List<DispenserSlot>): Int {
            var mask = 0
            slots.forEach { slot ->
                if (slot.filled && slot.slotNumber in 1..DeviceStatus.TOTAL_SLOTS) {
                    mask = mask or (1 shl (slot.slotNumber - 1))
                }
            }
            return mask and 0xFF
        }
    }
}
