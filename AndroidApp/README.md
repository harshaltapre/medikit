# MediKit Android Application (`AndroidApp/`)

Native **Kotlin + Jetpack Compose (Material 3)** companion mobile application for the **12-Slot (`3 × 4`) IoT Smart Medicine Reminder & Automatic Dispenser**.

## Core Features

1. **Welcome & Authentication:** Google Sign-In and Email/Password authentication issuing a deterministic, revocable **`SMD-*` permanent API key**.
2. **Home Dashboard & Medicine Analytics:**
   - Live **Online / Offline (`DS3231` RTC)** connection badge.
   - **Medicine Analytics** summary (**Total Given**, **Remaining `/12`**, **IR Verified %**, and per-medicine progress bars).
   - Swipeable **To Take** daily dose cards and **12-Slot Wheel (`Slots 1–4`, `5–8`, `9–12`)** cards with one-tap **`Drop 1 Pill`** and **`Edit / Load`**.
   - **Synced Alarms** list confirming hardware EEPROM retention (`ESP8266 EEPROM: N active · RTC retained`) and real-time **Pill Drop Logs**.
3. **`+` Set Alarm & Skip Dates:**
   - Select from the **3 registered medicines**, choose dose quantity (`1–4`), add **multiple daily `HH:mm` times**, and pick **`YYYY-MM-DD` Skip Dates** on which dispensing and notifications are suppressed.
4. **Settings & Live Hardware Telemetry:**
   - **API Key Management** (`Show/Hide`, `Copy Key`, `Regenerate` with automatic data migration and old-key revocation).
   - **My 3 Medicines (`4 Slots Each`)** quick editor & **`Load All 12 Wheel Slots`**.
   - **Live Hardware Telemetry** (`Wheel Slot`, `Dispensing State`, `ESP EEPROM Alarms`, `Wi-Fi RSSI`, and one-tap **`Sync RTC`**).
5. **Reboot-Safe Offline Notifications:**
   - `AlarmScheduler` caches schedules locally in `SharedPreferences` and `BootReceiver` restores exact `AlarmManager` alerts across `BOOT_COMPLETED`, `TIME_SET`, and `TIMEZONE_CHANGED`.

## Build Instructions

```bash
cd AndroidApp
./gradlew assembleDebug
```

The debug APK is generated at `app/build/outputs/apk/debug/app-debug.apk` (excluded from Git via `.gitignore`).

## Firebase Setup & Privacy

- Configure your own Firebase project (`Authentication` + `Realtime Database`) and place its `google-services.json` under `AndroidApp/app/`.
- Never publish personal signing keystores (`*.jks`, `*.keystore`), `local.properties`, or active `SMD-*` user API keys in public documentation.

