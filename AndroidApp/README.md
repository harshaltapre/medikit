# MediKit Android Application (`AndroidApp/`) — Real-Time Display & Controller

Native **Kotlin + Jetpack Compose (Material 3)** mobile application serving as the **primary real-time visual display, schedule controller, and notification hub** for the headless **Dual-Servo (`360°` + `180°`) + `DS3231` RTC + Li-Ion 8-Slot Smart Medicine Dispenser**.

## Core Real-Time Functionality

1. **Welcome & Authentication:** Google Sign-In and Email/Password login/registration issuing a deterministic, revocable **`SMD-*` permanent API key**.
2. **Real-Time Home Dashboard & Medicine Analytics:**
   - Live **Online / Offline (`DS3231` RTC)** connection badge.
   - **Medicine Analytics** summary (**Total Given**, **Remaining `/8`**, **Success %**, and per-medicine progress bars).
   - Swipeable **To Take** daily dose cards and **8-Slot Wheel (`Slots 1–8`)** cards with real-time filled/empty status, live `currentSlot` highlight, one-tap **`Drop 1 Pill`** (sub-second LAN HTTP `/drop` with Firebase `manualCommand` fallback), and **`Edit / Load`**.
   - **Synced Alarms** list confirming hardware EEPROM retention (`ESP8266 EEPROM: N active · RTC retained`) and real-time **Pill Drop Logs**.
3. **`+` Set Alarm & Skip Dates:**
   - Select any compartment (`Slot 1..8`) and medicine, choose dose quantity (`1–8`, with automatic matching-medicine slot fallback), add **multiple daily `HH:mm` times**, and pick **`YYYY-MM-DD` Skip Dates**.
4. **Settings & Live Hardware Display:**
   - **Real-Time Hardware Display** replacing physical LED/LCD modules: shows **`360° Rotor: Slot X/8 @ Y° · target Z · 180° Gate: state`**, **`DS3231 RTC Clock`**, **`ESP EEPROM Alarms`**, **`Li-ion + TP4056`** power tag, **`Wi-Fi RSSI`**, and one-tap **`Sync RTC`**.
   - **API Key Management** (`Show/Hide`, `Copy Key`, `Regenerate` with automatic RTDB data migration & old-key revocation) and **Load All 8 Wheel Slots**.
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
