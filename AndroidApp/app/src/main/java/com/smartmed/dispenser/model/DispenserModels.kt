package com.smartmed.dispenser.model

data class UserProfile(
    val uid: String = "",
    val name: String = "",
    val email: String = "",
    val apiKey: String = "",
    val apiKeyStatus: String = "active",
    val apiKeyCreatedAt: Long = 0L
)

/**
 * Live hardware & DS3231 RTC telemetry mirrored from
 * /apiKeys/{apiKey}/dispenser/{deviceId}/status.
 * Considers the dispenser online when lastSeenMs is within the last 90 seconds
 * (with generous negative skew tolerance for phone/server clock drift).
 */
data class DeviceStatus(
    val deviceId: String = "MEDI_001",
    val onlineFlag: Boolean = false,
    val lastSeenMs: Long = 0L,
    val rtcTime: String = "",
    val dispensingState: String = "idle",
    val slotFilledMask: Int = 0x07, // 8 bits: bit 0 = Slot 1 ... bit 7 = Slot 8
    val currentSlot: Int = 1,       // 1..8
    val previousSlot: Int = 1,
    val targetSlot: Int = 1,
    val wheelAngleDeg: Int = 0,     // Persisted physical center angle for currentSlot
    val totalSlots: Int = TOTAL_SLOTS,
    val syncedAlarmCount: Int = 0,
    val syncedRevision: Long = 0L,
    val syncedSlotsRevision: Long = 0L,
    val wifiRssi: Int = 0,
    val localIp: String = "",
    val pendingOfflineEvents: Int = 0
) {
    val isOnline: Boolean
        get() = isOnlineAt(System.currentTimeMillis())

    fun isOnlineAt(nowMs: Long): Boolean {
        if (!onlineFlag || lastSeenMs <= 0L) return false
        val ageMs = nowMs - lastSeenMs
        return ageMs in -120_000L..90_000L
    }

    fun isSlotFilled(slotNumber: Int): Boolean {
        if (slotNumber !in 1..TOTAL_SLOTS) return false
        return (slotFilledMask and (1 shl (slotNumber - 1))) != 0
    }

    companion object {
        const val TOTAL_SLOTS = 8
    }
}

/**
 * Represents 1 of the 8 customizable physical compartments on the rotary wheel.
 * Each slot independently holds a user-assigned medicine name, dosage, loaded
 * state (1 pill per compartment), and total dispensed counter.
 */
data class DispenserSlot(
    val slotNumber: Int = 1,        // 1..8
    val name: String = "",          // Custom medicine name (blank = unassigned)
    val dosage: String = "",        // e.g. "500mg"
    val filled: Boolean = false,    // true = loaded, false = empty/dispensed
    val givenQty: Int = 0           // Total pills dispensed from this slot
) {
    val isAssigned: Boolean
        get() = name.isNotBlank()

    val displayName: String
        get() = name.ifBlank { "Empty Slot $slotNumber" }
}

/**
 * Alarm schedule targeting a specific physical compartment (Slot 1..8).
 * Supports multiple daily trigger times ("08:00", "20:00") and explicit skip dates
 * ("YYYY-MM-DD") on which the medicine will NOT be dispensed or alerted.
 */
data class MedicineAlarm(
    val id: String = "",
    val slotNumber: Int = 1,                    // 1..8
    val medicineName: String = "",
    val times: List<String> = listOf("08:00"),  // Multiple HH:mm times
    val quantity: Int = 1,                      // 1..8 (extra pills pull matching-name slots)
    val enabled: Boolean = true,
    val skipDates: List<String> = emptyList()   // YYYY-MM-DD dates to skip
)

/**
 * Dispensing record logged by ESP8266 or manual app command.
 */
data class DispensingEvent(
    val id: String = "",
    val slotNumber: Int = 1,                    // Physical slot 1..8
    val medicineName: String = "",
    val scheduledQty: Int = 1,
    val dispensedQty: Int = 1,
    val source: String = "rtc_alarm",           // "rtc_alarm" | "manual_app"
    val status: String = "completed",           // "completed" | "partial" | "failed"
    val timestampMs: Long = System.currentTimeMillis(),
    val dateStr: String = ""
)

data class DispenserAnalytics(
    val totalGiven: Int = 0,
    val totalLoaded: Int = 0,
    val totalCapacity: Int = DeviceStatus.TOTAL_SLOTS,
    val assignedSlots: Int = 0,
    val completedEvents: Int = 0,
    val failedEvents: Int = 0
) {
    val adherencePercent: Int
        get() {
            val total = completedEvents + failedEvents
            return if (total == 0) 100 else ((completedEvents * 100) / total).coerceIn(0, 100)
        }
}
