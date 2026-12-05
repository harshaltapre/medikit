# MediKit – 12-Slot IoT Smart Medicine Reminder & Automatic Dispenser

A clean, minimal **12-Slot (3 Medicines × 4 Single-Pill Slots) Automatic Medicine Dispenser** designed for easy **PVC foam sheet (Sunboard)** fabrication, combining:

1. **Streamlined Android App (`AndroidApp/`):** Kotlin + Jetpack Compose + Material 3 + Firebase Auth & Realtime Database + Local `AlarmManager` notifications (works even if the dispenser is offline).
2. **Direct Firebase Realtime Database Sync (Free Spark Plan):** No paid Cloud Functions required — both Android and NodeMCU ESP8266 sync directly over `/dispenser/{DEVICE_ID}` (`medkit-1-default-rtdb`).
3. **NodeMCU ESP8266 Firmware (`SmartMedicineDispenser/`):** Drives a **12-slot circular PVC foam wheel (`30°` clock-face spacing)** with selectable **NEMA 17 (`A4988`)** or **5V `28BYJ-48` (`ULN2003`)** stepper motor, a mandatory **`SG90` bottom drop-gate shutter**, **IR pill-drop counter**, **DS3231 RTC**, **16×2 I²C LCD**, and **BC547 buzzer**.

---

## Mechanical Design — 12-Slot PVC Foam Sheet Wheel (`3 × 4`)

- **Wheel Geometry:** `18 cm` diameter disc cut from **3mm PVC foam sheet**, with a **`4 cm` central hub circle** and **12 radial divider fins spaced every `30°`** (identical to a 12-hour clock face).
- **Fixed Slot Mapping (1 Pill per Physical Slot — Zero Stacking / Zero Jamming):**
  - **Slots 1–4** → **Medicine 1** (up to 4 pills)
  - **Slots 5–8** → **Medicine 2** (up to 4 pills)
  - **Slots 9–12** → **Medicine 3** (up to 4 pills)
- **Bottom Plate & Mandatory `SG90` Shutter:** A stationary **5mm PVC foam base plate** (double-layered to `10 mm` under a `NEMA 17` motor) with **1 drop hole** and a `45°` angled slide chute. The **`SG90` servo arm stays `CLOSED (0°)` while the wheel rotates across filled slots**, opening to `90°` only when the target slot stops over the drop hole.

---

## Repository Structure

```text
Smart medicine Dispenser/
├── README.md
├── AndroidApp/                            # Streamlined Kotlin + Jetpack Compose Material 3 app
│   └── app/src/main/java/com/smartmed/dispenser/
│       ├── MainActivity.kt                # Google Sign-In, Notification permission & Compose entry
│       ├── model/DispenserModels.kt       # 3×4 MedicineSlotGroup, MedicineAlarm, Analytics, DeviceStatus
│       ├── data/FirebaseRepository.kt     # Direct RTDB sync under /dispenser/{deviceId}/
│       ├── notifications/
│       │   ├── AlarmScheduler.kt          # Local AlarmManager sync & Dispenser-Offline alerts
│       │   └── AlarmReceiver.kt           # Daily local notifications honoring skipDates
│       ├── ui/DispenserViewModel.kt       # StateFlow, analytics, 12-bit slot mask & heartbeat watchdog
│       ├── ui/DispenserScreens.kt         # 3-Tab UI: Analytics (Home), My Medicines, Alarms
│       └── fcm/DispenserMessagingService.kt
├── SmartMedicineDispenser/                # NodeMCU ESP8266 Arduino C++ firmware (12-slot)
│   ├── SmartMedicineDispenser.ino         # Main loop & 115200-baud Serial CLI
│   ├── config.h                           # NEMA 17 / 28BYJ-48 toggle, pins, Wi-Fi & RTDB URL
│   ├── dispenser_control.h                # Shortest-path 30° indexing, SG90 shutter & IR drop counter
│   ├── reminder_scheduler.h               # 12-slot bitmask, multi-alarm + skipDates & EEPROM (0x4D54)
│   ├── firebase_client.h                  # Direct RTDB HTTPS REST (.json) sync + manualCommand handler
│   ├── rtc_manager.h                      # DS3231 I²C timekeeping & bus health monitor
│   ├── lcd_manager.h                      # Flicker-free 16×2 I²C LCD status views
│   └── README.md
└── doc/                                   # Academic 50% Progress Reports (DOCX & PDF)
```

---

## Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E)

Toggle `#define USE_ULN2003_28BYJ48` in [`SmartMedicineDispenser/config.h`](SmartMedicineDispenser/config.h):
- **`0` (Default — `NEMA 17 + A4988`):** Uses 2 motor pins (`D5 STEP`, `D6 DIR`) and keeps the `D3` physical Acknowledge/Sync button.
- **`1` (`28BYJ-48 + ULN2003` — 5V Single Rail):** Lightweight motor for PVC foam; uses 4 pins (`D5, D6, D8, D3`) powered from one **5V 2A** supply alongside the `SG90`, `LCD`, and `Buzzer`.

| Component | Signal | NodeMCU Pin | ESP8266 GPIO | Notes |
| --- | --- | :---: | :---: | --- |
| DS3231 RTC & 16×2 LCD | SDA / SCL | `D2` / `D1` | GPIO 4 / 5 | Shared 3.3V-safe I²C bus (`0x68` RTC, `0x27` LCD) |
| A4988 (`USE_ULN2003=0`) | `STEP` / `DIR` | `D5` / `D6` | GPIO 14 / 12 | `30°` per slot (`1/8` microstep recommended) |
| ULN2003 (`USE_ULN2003=1`) | `IN1..IN4` | `D5,D6,D8,D3` | GPIO 14,12,15,0 | 5V `28BYJ-48` (`2048` full steps/rev) |
| SG90 Bottom Gate Shutter | PWM Signal | `D7` | GPIO 13 | `0°` closed while rotating; `90°` open to drop |
| IR Obstacle Drop Sensor | OUT | `D4` | GPIO 2 | Active `LOW` (`INPUT_PULLUP`), verifies drop |
| Active Buzzer Stage | Control | `D0` | GPIO 16 | Via `1 kΩ` resistor to `BC547` NPN base |
| Ack / Sync Button (`A4988` only) | Signal | `D3` | GPIO 0 | Short press: ack/sync; 2 s hold: reset today's flags |

---

## API-Key-Scoped Firebase Realtime Database Schema (`/apiKeys/{USER_API_KEY}/dispenser/MEDI_001/`)

No paid Cloud Functions are needed. Signing into the MediKit app issues a permanent **`SMD-...` API key** (view/copy/regenerate in **Settings → API Key Management**). Both the Android app and ESP8266 stream telemetry and commands under `https://medkit-1-default-rtdb.firebaseio.com/apiKeys/{USER_API_KEY}/dispenser/{DEVICE_ID}/`:

- `status`: `online`, `lastSeenMs` (server timestamp), `rtcTime`, `dispensingState`, `slotFilledMask` (`0x0FFF` = all 12 slots loaded), `currentSlot` (`1–12`), `syncedAlarmCount`, `syncedRevision`, `wifiRssi`, `pendingOfflineEvents`.
- `medicines/med1..med3`: `name`, `dosage`, `remainingQty` (`0–4`), `givenQty` (analytics total), `startSlot`, `endSlot`.
- `alarms/{alarmId}` + `alarmsRevision`: `medicineId` (`1–3`), `medicineName`, `times` (`["08:00", "20:00"]`), `quantity` (`1–4`), `enabled`, `skipDates` (`["2026-12-05"]`). Recorded permanently in ESP8266 EEPROM until deleted from mobile.
- `manualCommand`: Instant `"Drop 1 Pill"` trigger from the Android app (`status: "pending"` → `"completed"`).
- `history/{eventId}`: IR-verified drop telemetry (`slotNumber` `1..12`, `dispensedQty`, `source`, `status`, `timestampMs`).

---

## Streamlined MediKit Android App (Original UI, 3 Focused Tabs)

1. **Home (Analytics, Wheel & Logs):** Original MediKit dashboard (`PortraitAvatar`, month/day selector, swipeable `To take` dose cards) plus the **Medicine Analytics** summary (**Given / Remaining `X/12` / Verified %** & per-medicine progress bars), visual **12-slot wheel cards (`Slots 1–4`, `5–8`, `9–12`)** with one-tap **`Drop 1 Pill`** and **`Edit / Load`**, active **Synced Alarms** (showing ESP8266 EEPROM confirmation), and real-time drop logs.
2. **`+` (Set Alarm & Skip Dates):** Original curved dark-teal header screen to pick strictly from your **3 registered medicines**, set **quantity per alarm**, add **multiple daily times**, and pick **Skip Dates (`YYYY-MM-DD`)** on which dispensing and notifications will not fire.
3. **Settings (API Key, My 3 Medicines & Hardware Telemetry):** Original MediKit profile header, **API Key Management** (`Show/Hide`, `Copy Key`, `Regenerate` with safe data migration + old-key revocation), **My 3 Medicines (`4 slots each`)**, live **Hardware & RTC Telemetry** (`Slot`, `ESP EEPROM Alarms`, `Wi-Fi RSSI`, `Sync RTC`), and Log Out.
4. **Offline-Safe Notifications & Persistent RTC Alarms:** Syncs every alarm to **Android `AlarmManager` + `SharedPreferences` + `BootReceiver`** (survives offline mode and phone reboots) and stores every synchronized alarm permanently in **ESP8266 EEPROM (`DS3231` RTC)** until you explicitly delete it on mobile, uploading offline drop telemetry automatically once Wi-Fi reconnects.

---

## Quick Setup

1. **Android App (`AndroidApp/`):** Open in Android Studio (or run `.\gradlew.bat assembleDebug`), sign in with Google or Email, open **Settings → API Key Management**, copy your permanent **`SMD-...`** key, register your 3 medicines, and configure alarms.
2. **ESP8266 Firmware (`SmartMedicineDispenser/`):**
   - Install **RTClib**, **LiquidCrystal I2C**, and **ArduinoJson** (v7+) for board **NodeMCU 1.0 (ESP-12E Module)**.
   - Set `USE_ULN2003_28BYJ48` (`0` or `1`), `WIFI_STA_SSID`, `WIFI_STA_PASS`, `USER_API_KEY` (your `SMD-...` key), and `DEVICE_ID` (`"MEDI_001"`) in [`SmartMedicineDispenser/config.h`](SmartMedicineDispenser/config.h) — or update the key anytime over Serial via `APIKEY SMD-...`.
   - Flash and open Serial Monitor (`115200` baud) to calibrate Slot 1 (`STEP` / `HOME`) and test (`STATUS`, `APIKEY SMD-...`, `DROP 1 1`, `SLOT 5`, `LOAD 1 4`, `SYNC`).
