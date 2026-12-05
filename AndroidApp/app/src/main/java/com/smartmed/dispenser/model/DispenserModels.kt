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
 * Considers the dispenser online when lastSeenMs is within the last 90 seconds.
 */
data class DeviceStatus(
    val deviceId: String = "MEDI_001",
    val onlineFlag: Boolean = false,
    val lastSeenMs: Long = 0L,
    val rtcTime: String = "",
    val dispensingState: String = "idle",
    val slotFilledMask: Int = 0x0FFF, // 12 bits: bit 0 = Slot 1 ... bit 11 = Slot 12
    val currentSlot: Int = 1,
    val syncedAlarmCount: Int = 0,
    val syncedRevision: Long = 0L,
    val wifiRssi: Int = 0,
    val pendingOfflineEvents: Int = 0
) {
    val isOnline: Boolean
        get() {
            if (!onlineFlag || lastSeenMs <= 0L) return false
            val ageMs = System.currentTimeMillis() - lastSeenMs
            return ageMs in -60_000L..90_000L
        }

    fun isSlotFilled(slotNumber: Int): Boolean {
        if (slotNumber !in 1..12) return false
        return (slotFilledMask and (1 shl (slotNumber - 1))) != 0
    }
}

/**
 * Represents 1 of the 3 registered medicines mapped to 4 single-pill physical slots
 * on the 12-slot PVC rotary wheel:
 *  - Medicine 1 -> Slots 1..4
 *  - Medicine 2 -> Slots 5..8
 *  - Medicine 3 -> Slots 9..12
 */
data class MedicineSlotGroup(
    val id: Int = 1,                // 1..3
    val name: String = "",
    val dosage: String = "",
    val totalSlots: Int = 4,        // Fixed 4 physical slots per medicine
    val remainingQty: Int = 4,      // 0..4 pills currently loaded
    val givenQty: Int = 0,          // Total pills dispensed/given (analytics)
    val startSlot: Int = 1,         // 1, 5, or 9
    val endSlot: Int = 4            // 4, 8, or 12
) {
    val isLowStock: Boolean
        get() = remainingQty <= 1

    val displayName: String
        get() = name.ifBlank { "Medicine $id" }
}

/**
 * Alarm schedule linked to one of the 3 registered medicines.
 * Supports multiple daily trigger times ("08:00", "20:00") and explicit skip dates
 * ("YYYY-MM-DD") on which the medicine will NOT be dispensed or alerted.
 */
data class MedicineAlarm(
    val id: String = "",
    val medicineId: Int = 1,                    // 1..3
    val medicineName: String = "",
    val times: List<String> = listOf("08:00"),  // Multiple HH:mm times
    val quantity: Int = 1,                      // 1..4 pills to dispense per alarm
    val enabled: Boolean = true,
    val skipDates: List<String> = emptyList()   // YYYY-MM-DD dates to skip
)

/**
 * Dispensing record logged by ESP8266 IR drop confirmation or manual app drop.
 */
data class DispensingEvent(
    val id: String = "",
    val medicineId: Int = 1,
    val medicineName: String = "",
    val slotNumber: Int = 1,                    // Physical slot 1..12
    val scheduledQty: Int = 1,
    val dispensedQty: Int = 1,                  // Verified quantity given
    val source: String = "rtc_alarm",           // "rtc_alarm" | "manual_app"
    val status: String = "completed",           // "completed" | "partial" | "failed"
    val timestampMs: Long = System.currentTimeMillis(),
    val dateStr: String = ""
)

data class DispenserAnalytics(
    val totalGiven: Int = 0,
    val totalRemaining: Int = 12,
    val totalCapacity: Int = 12,
    val completedEvents: Int = 0,
    val failedEvents: Int = 0
) {
    val adherencePercent: Int
        get() {
            val total = completedEvents + failedEvents
            return if (total == 0) 100 else ((completedEvents * 100) / total).coerceIn(0, 100)
        }
}
