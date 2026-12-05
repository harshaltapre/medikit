package com.smartmed.dispenser.fcm

import com.google.firebase.database.FirebaseDatabase
import com.google.firebase.messaging.FirebaseMessagingService
import com.google.firebase.messaging.RemoteMessage
import com.smartmed.dispenser.data.FirebaseRepository
import com.smartmed.dispenser.notifications.AlarmScheduler

class DispenserMessagingService : FirebaseMessagingService() {

    override fun onNewToken(token: String) {
        super.onNewToken(token)
        val rtdb = FirebaseDatabase.getInstance("https://medkit-1-default-rtdb.firebaseio.com")
        rtdb.getReference("dispenser/${FirebaseRepository.DEFAULT_DEVICE_ID}/fcmToken")
            .setValue(token)
    }

    override fun onMessageReceived(message: RemoteMessage) {
        super.onMessageReceived(message)
        val title = message.notification?.title ?: message.data["title"] ?: "MediKit Alert"
        val body = message.notification?.body ?: message.data["body"] ?: "Medicine update received."
        AlarmScheduler.showLocalNotification(
            context = this,
            notificationId = System.currentTimeMillis().toInt(),
            title = title,
            body = body
        )
    }
}
