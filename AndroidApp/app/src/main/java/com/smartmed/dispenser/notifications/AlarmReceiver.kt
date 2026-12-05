package com.smartmed.dispenser.notifications

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.Build
import androidx.core.app.NotificationCompat
import com.smartmed.dispenser.MainActivity
import com.smartmed.dispenser.R
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Fires local Android notifications at scheduled medicine alarm times even when
 * the ESP8266 dispenser is offline or disconnected from Wi-Fi.
 * Automatically honors skipDates ("YYYY-MM-DD") configured in the alarm.
 */
class AlarmReceiver : BroadcastReceiver() {

    override fun onReceive(context: Context, intent: Intent) {
        val medicineName = intent.getStringExtra(EXTRA_MEDICINE_NAME) ?: "Medicine"
        val quantity = intent.getIntExtra(EXTRA_QUANTITY, 1)
        val timeLabel = intent.getStringExtra(EXTRA_TIME_LABEL) ?: ""
        val skipDates = intent.getStringArrayListExtra(EXTRA_SKIP_DATES).orEmpty()
        val requestCode = intent.getIntExtra(EXTRA_REQUEST_CODE, 0)
        val hour = intent.getIntExtra(EXTRA_HOUR, -1)
        val minute = intent.getIntExtra(EXTRA_MINUTE, -1)

        val todayStr = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date())
        if (todayStr !in skipDates) {
            val title = "Medicine Time: $medicineName"
            val body = "Scheduled dose: $quantity pill(s) at $timeLabel. Dispenser RTC alarm active."
            AlarmScheduler.showLocalNotification(
                context = context,
                notificationId = (requestCode.takeIf { it != 0 } ?: System.currentTimeMillis().toInt()),
                title = title,
                body = body
            )
        }

        // Reschedule for tomorrow at the same HH:mm so daily reminders continue reliably
        if (hour in 0..23 && minute in 0..59 && requestCode != 0) {
            AlarmScheduler.scheduleSingleDailyTrigger(
                context = context,
                requestCode = requestCode,
                medicineName = medicineName,
                quantity = quantity,
                timeLabel = timeLabel,
                hour = hour,
                minute = minute,
                skipDates = skipDates,
                forceNextDay = true
            )
        }
    }

    companion object {
        const val EXTRA_MEDICINE_NAME = "extra_medicine_name"
        const val EXTRA_QUANTITY = "extra_quantity"
        const val EXTRA_TIME_LABEL = "extra_time_label"
        const val EXTRA_SKIP_DATES = "extra_skip_dates"
        const val EXTRA_REQUEST_CODE = "extra_request_code"
        const val EXTRA_HOUR = "extra_hour"
        const val EXTRA_MINUTE = "extra_minute"
    }
}
