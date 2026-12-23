package com.smartmed.dispenser.notifications

import android.app.AlarmManager
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import androidx.core.app.NotificationCompat
import com.smartmed.dispenser.MainActivity
import com.smartmed.dispenser.R
import com.smartmed.dispenser.model.MedicineAlarm
import org.json.JSONArray
import org.json.JSONObject
import java.util.Calendar
import kotlin.math.abs

/**
 * Synchronizes medicine alarms with Android AlarmManager AND caches them in SharedPreferences
 * so the user always gets timely mobile notifications—even if the hardware dispenser is
 * disconnected OR the phone restarts offline—while honoring skipDates ("YYYY-MM-DD").
 */
object AlarmScheduler {

    private const val PREFS_NAME = "medikit_alarm_prefs"
    private const val KEY_ACTIVE_CODES = "active_request_codes"
    private const val KEY_SAVED_ALARMS_JSON = "saved_alarms_json"
    private const val CHANNEL_ID = "smartmed_alerts"
    private const val OFFLINE_NOTIF_ID = 9001

    fun syncAlarms(context: Context, alarms: List<MedicineAlarm>) {
        persistAlarms(context, alarms)
        scheduleAlarmList(context, alarms)
    }

    /**
     * Re-arms all locally persisted medicine alarms after phone boot or time/timezone change.
     */
    fun rescheduleSavedAlarms(context: Context) {
        val saved = loadPersistedAlarms(context)
        scheduleAlarmList(context, saved)
    }

    private fun scheduleAlarmList(context: Context, alarms: List<MedicineAlarm>) {
        val prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        val alarmManager = context.getSystemService(Context.ALARM_SERVICE) as AlarmManager

        // Cancel previously registered triggers
        val oldCodes = prefs.getStringSet(KEY_ACTIVE_CODES, emptySet()).orEmpty()
        oldCodes.forEach { codeStr ->
            codeStr.toIntOrNull()?.let { code ->
                val cancelIntent = Intent(context, AlarmReceiver::class.java)
                val pi = PendingIntent.getBroadcast(
                    context,
                    code,
                    cancelIntent,
                    PendingIntent.FLAG_NO_CREATE or PendingIntent.FLAG_IMMUTABLE
                )
                if (pi != null) {
                    alarmManager.cancel(pi)
                    pi.cancel()
                }
            }
        }

        val newCodes = mutableSetOf<String>()
        alarms.filter { it.enabled }.forEach { alarm ->
            alarm.times.forEach { timeStr ->
                val parsed = parseHhMm(timeStr) ?: return@forEach
                val (hour, minute) = parsed
                val reqCode = abs("${alarm.id}_$timeStr".hashCode()) % 80000 + 100
                newCodes.add(reqCode.toString())
                scheduleSingleDailyTrigger(
                    context = context,
                    requestCode = reqCode,
                    medicineName = alarm.medicineName.ifBlank { "Slot ${alarm.slotNumber}" },
                    quantity = alarm.quantity,
                    timeLabel = timeStr,
                    hour = hour,
                    minute = minute,
                    skipDates = alarm.skipDates,
                    forceNextDay = false
                )
            }
        }

        prefs.edit().putStringSet(KEY_ACTIVE_CODES, newCodes).apply()
    }

    fun scheduleSingleDailyTrigger(
        context: Context,
        requestCode: Int,
        medicineName: String,
        quantity: Int,
        timeLabel: String,
        hour: Int,
        minute: Int,
        skipDates: List<String>,
        forceNextDay: Boolean
    ) {
        val alarmManager = context.getSystemService(Context.ALARM_SERVICE) as AlarmManager
        val intent = Intent(context, AlarmReceiver::class.java).apply {
            putExtra(AlarmReceiver.EXTRA_MEDICINE_NAME, medicineName)
            putExtra(AlarmReceiver.EXTRA_QUANTITY, quantity)
            putExtra(AlarmReceiver.EXTRA_TIME_LABEL, timeLabel)
            putStringArrayListExtra(AlarmReceiver.EXTRA_SKIP_DATES, ArrayList(skipDates))
            putExtra(AlarmReceiver.EXTRA_REQUEST_CODE, requestCode)
            putExtra(AlarmReceiver.EXTRA_HOUR, hour)
            putExtra(AlarmReceiver.EXTRA_MINUTE, minute)
        }
        val pi = PendingIntent.getBroadcast(
            context,
            requestCode,
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val cal = Calendar.getInstance().apply {
            set(Calendar.HOUR_OF_DAY, hour)
            set(Calendar.MINUTE, minute)
            set(Calendar.SECOND, 0)
            set(Calendar.MILLISECOND, 0)
            if (forceNextDay || timeInMillis <= System.currentTimeMillis()) {
                add(Calendar.DAY_OF_MONTH, 1)
            }
        }

        runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && !alarmManager.canScheduleExactAlarms()) {
                alarmManager.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, cal.timeInMillis, pi)
            } else {
                alarmManager.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, cal.timeInMillis, pi)
            }
        }.onFailure {
            alarmManager.set(AlarmManager.RTC_WAKEUP, cal.timeInMillis, pi)
        }
    }

    fun notifyDispenserOffline(context: Context, deviceId: String) {
        showLocalNotification(
            context = context,
            notificationId = OFFLINE_NOTIF_ID,
            title = "Dispenser Disconnected ($deviceId)",
            body = "Hardware is offline. Saved ESP8266 DS3231 RTC & mobile alarms remain active."
        )
    }

    fun showLocalNotification(
        context: Context,
        notificationId: Int,
        title: String,
        body: String
    ) {
        val manager = context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "Medicine Alerts",
                NotificationManager.IMPORTANCE_HIGH
            ).apply {
                description = "Scheduled medicine alarms, drop confirmations, and device offline alerts"
                enableVibration(true)
            }
            manager.createNotificationChannel(channel)
        }

        val launchIntent = Intent(context, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP
        }
        val pi = PendingIntent.getActivity(
            context,
            0,
            launchIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val notif = NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_launcher_foreground)
            .setContentTitle(title)
            .setContentText(body)
            .setStyle(NotificationCompat.BigTextStyle().bigText(body))
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setDefaults(NotificationCompat.DEFAULT_ALL)
            .setAutoCancel(true)
            .setContentIntent(pi)
            .build()

        runCatching { manager.notify(notificationId, notif) }
    }

    private fun persistAlarms(context: Context, alarms: List<MedicineAlarm>) {
        runCatching {
            val arr = JSONArray()
            alarms.forEach { a ->
                val obj = JSONObject().apply {
                    put("id", a.id)
                    put("slotNumber", a.slotNumber)
                    put("medicineName", a.medicineName)
                    put("quantity", a.quantity)
                    put("enabled", a.enabled)
                    put("times", JSONArray(a.times))
                    put("skipDates", JSONArray(a.skipDates))
                }
                arr.put(obj)
            }
            context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                .edit()
                .putString(KEY_SAVED_ALARMS_JSON, arr.toString())
                .apply()
        }
    }

    private fun loadPersistedAlarms(context: Context): List<MedicineAlarm> {
        return runCatching {
            val raw = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                .getString(KEY_SAVED_ALARMS_JSON, null) ?: return emptyList()
            val arr = JSONArray(raw)
            val result = mutableListOf<MedicineAlarm>()
            for (i in 0 until arr.length()) {
                val obj = arr.getJSONObject(i)
                val timesArr = obj.optJSONArray("times") ?: JSONArray()
                val times = (0 until timesArr.length()).mapNotNull { idx ->
                    timesArr.optString(idx).takeIf { it.isNotBlank() }
                }
                val skipArr = obj.optJSONArray("skipDates") ?: JSONArray()
                val skipDates = (0 until skipArr.length()).mapNotNull { idx ->
                    skipArr.optString(idx).takeIf { it.isNotBlank() }
                }
                result.add(
                    MedicineAlarm(
                        id = obj.optString("id"),
                        slotNumber = obj.optInt("slotNumber", obj.optInt("medicineId", 1)).coerceIn(1, 8),
                        medicineName = obj.optString("medicineName", "Medicine"),
                        times = times,
                        quantity = obj.optInt("quantity", 1),
                        enabled = obj.optBoolean("enabled", true),
                        skipDates = skipDates
                    )
                )
            }
            result
        }.getOrDefault(emptyList())
    }

    private fun parseHhMm(value: String): Pair<Int, Int>? {
        val parts = value.trim().split(":")
        if (parts.size != 2) return null
        val h = parts[0].toIntOrNull() ?: return null
        val m = parts[1].toIntOrNull() ?: return null
        return if (h in 0..23 && m in 0..59) h to m else null
    }
}
