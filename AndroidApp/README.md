# MediKit Android Application (`AndroidApp/`) — Real-Time Display & Controller

Native **Kotlin + Jetpack Compose (Material 3)** mobile application serving as the **primary real-time visual display, schedule controller, and notification hub** for the headless **Dual-Servo (`360°` + `180°`) + `DS3231` RTC + Li-Ion Smart Medicine Dispenser**.

## Core Real-Time Functionality

1. **Welcome & Authentication:** Google Sign-In and Email/Password login/registration issuing a deterministic, revocable **`SMD-*` permanent API key**.
2. **Real-Time Home Dashboard & Medicine Analytics:**
   - Live **Online / Offline (`DS3231` RTC)** connection badge.
   - **Medicine Analytics** summary (**Total Given**, **Remaining `/12`**, **Success %**, and per-medicine progress bars).
   - Swipeable **To Take** daily dose cards and **12-Slot Wheel (`Slots 1–4`, `5–8`, `9–12`)** cards with real-time filled/empty slot dots, one-tap **`Drop 1 Pill`** (`manualCommand`), and **`Edit / Load`**.
   - **Synced Alarms** list confirming hardware EEPROM retention (`ESP8266 EEPROM: N active · RTC retained`) and real-time **Pill Drop Logs**.
3. **`+` Set Alarm & Skip Dates:**
   - Select strictly from the **3 registered medicines**, choose dose quantity (`1–4`), add **multiple daily `HH:mm` times**, and pick **`YYYY-MM-DD` Skip Dates**.
4. **Settings & Live Hardware Display:**
   - **Real-Time Hardware Display** replacing physical LED/LCD modules: shows **`360° Rotor: Slot X/12`**, **`180° Gate State`**, **`DS3231 RTC Clock`**, **`ESP EEPROM Alarms`**, **`Li-ion + TP4056`** power tag, **`Wi-Fi RSSI`**, and one-tap **`Sync RTC`**.
   - **API Key Management** (`Show/Hide`, `Copy Key`, `Regenerate` with automatic RTDB data migration & old-key revocation) and **Load All 12 Wheel Slots**.
5. **Reboot-Safe Offline Notifications:**
   - `AlarmScheduler` caches schedules in `SharedPreferences` and `BootReceiver` restores exact `AlarmManager` alerts across `BOOT_COMPLETED`, `TIME_SET`, and `TIMEZONE_CHANGED`, paired with a **90-second hardware offline watchdog**.

## Build Instructions

```bash
cd AndroidApp
./gradlew assembleDebug
```

## Firebase Setup & Privacy

- Place your own Firebase `google-services.json` under `AndroidApp/app/` (`Authentication` + `Realtime Database`).
- Never publish personal keystores (`*.jks`, `*.keystore`), `local.properties`, or active `SMD-*` API keys in public documentation.
