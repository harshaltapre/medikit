# MediKit — IoT-Based Smart Medicine Reminder & Automatic Dispenser

An offline-resilient **12-Slot (`3 Medicines × 4 Single-Pill Slots`) Automatic Medicine Dispenser** engineered for minimal **`3 mm` (`0.3 cm`) PVC foam board (Sunboard)** fabrication, closed-loop infrared (IR) drop verification, battery-backed `DS3231` RTC scheduling, and real-time Android telemetry.

---

## Key Highlights

1. **Jam-Free 12-Slot (`3 × 4`) Rotary Wheel:** `16.0 cm` diameter open-bottom wheel inside a compact `18.0 × 18.0 × 10.0 cm` `3 mm` PVC enclosure (`30°` clock-face spacing, **1 pill per physical slot**). An under-deck **`SG90` shutter** stays `CLOSED (0°)` during rotation and opens (`90°`) only over the target slot.
2. **Closed-Loop IR Drop Verification:** Active-`LOW` IR sensor on the `45°` chute verifies physical tablet release (`10 ms` debounce) and executes one automatic retry if needed before updating slot inventory.
3. **True Offline Autonomy (`DS3231` RTC + Checksummed EEPROM):** Synchronized schedules, `YYYY-MM-DD` skip dates, and the 12-bit `slotFilledMask` are stored in `2,048`-byte XOR-checksummed EEPROM (`0x4D55`) so doses dispense reliably without Wi-Fi until explicitly deleted from the app.
4. **MediKit Android App (`Kotlin` + `Jetpack Compose`):** Features live **Medicine Analytics**, visual **12-slot wheel controls**, **Multi-Time Alarms + Skip Dates**, **Permanent `SMD-*` API-Key Telemetry**, and reboot-safe local `AlarmManager` notifications (`BootReceiver`).

---

## Repository Structure

```text
.
├── README.md                              # Public project overview & quick-start guide
├── AndroidApp/                            # Kotlin + Jetpack Compose Material 3 mobile app
│   ├── README.md                          # Android build & Firebase setup guide
│   └── app/src/main/java/com/smartmed/dispenser/
│       ├── MainActivity.kt                # Sign-in, permissions & Compose entry point
│       ├── model/DispenserModels.kt       # 3×4 MedicineSlotGroup, MedicineAlarm, Analytics
│       ├── data/FirebaseRepository.kt     # API-key-scoped RTDB telemetry & sync
│       ├── notifications/                 # AlarmScheduler, AlarmReceiver & BootReceiver
│       ├── ui/                            # DispenserViewModel & MediKit Compose screens
│       └── fcm/DispenserMessagingService.kt
├── SmartMedicineDispenser/                # NodeMCU ESP8266 C++ non-blocking firmware
│   ├── README.md                          # Firmware modules, CLI commands & build guide
│   ├── SmartMedicineDispenser.ino         # Main loop, button handler & 115200-baud CLI
│   ├── config.h                           # Driver toggle, GPIO map & placeholder config
│   ├── dispenser_control.h                # Shortest-path 30° indexing, SG90 & IR check
│   ├── reminder_scheduler.h               # 12-bit slot mask, skipDates & EEPROM (0x4D55)
│   ├── firebase_client.h                  # API-key REST sync & live hardware telemetry
│   ├── rtc_manager.h                      # DS3231 I2C timekeeping & health monitor
│   └── lcd_manager.h                      # Flicker-free 16×2 I2C LCD views
└── doc/                                   # Project reports, IEEE paper, PPT & CAD sheets
    ├── README.md                          # Index of reports, presentation & blueprints
    ├── Smart_Medicine_Dispenser_IEEE_Research_Paper.docx
    ├── Smart_Medicine_Reminder_Final_Project_Report.docx
    ├── Smart_Medicine_Reminder_Final_Presentation.pptx
    ├── Smart_Medicine_Reminder_50_Percent_Progress_Report.docx
    ├── pvc_3mm_design/                    # 3 mm (0.3 cm) PVC exploded & cm cut-sheets
    └── images/                            # Linked figure/photo slots for report & PPT
```

---

## Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E)

Configure `#define USE_ULN2003_28BYJ48` in [`SmartMedicineDispenser/config.h`](./SmartMedicineDispenser/config.h):
- **`0` (Default — `NEMA 17 + A4988`):** 2 pins (`D5 STEP`, `D6 DIR`) + keeps `D3` physical Acknowledge/Sync button.
- **`1` (`28BYJ-48 + ULN2003` — 5V Single Rail):** 4 pins (`D5, D6, D8, D3`) powered from one regulated `5V` supply.

| Module / Component | Signal | NodeMCU Pin | ESP8266 GPIO | Role |
| :--- | :--- | :---: | :---: | :--- |
| DS3231 RTC & 16×2 LCD | `SDA` / `SCL` | `D2` / `D1` | GPIO 4 / 5 | Shared I²C bus (`0x68` RTC, `0x27` LCD) |
| A4988 Stepper (`=0`) | `STEP` / `DIR` | `D5` / `D6` | GPIO 14 / 12 | `30°` per slot shortest-path indexing |
| ULN2003 Stepper (`=1`) | `IN1..IN4` | `D5,D6,D8,D3` | GPIO 14,12,15,0 | 5V `28BYJ-48` (`2048` steps/rev) |
| SG90 Gate Shutter | PWM | `D7` | GPIO 13 | `0°` closed while moving; `90°` open at target |
| IR Drop Sensor | `OUT` | `D4` | GPIO 2 | Active `LOW` (`10 ms` debounce), verifies drop |
| Active Buzzer (`BC547`) | Base Drive | `D0` | GPIO 16 | Audible reminder & tactile confirmation |
| Ack / Sync Button (`=0`) | Input | `D3` | GPIO 0 | Short press: ack/sync; `2 s` hold: reset flags |

---

## Sanitized Firebase Realtime Database Schema

Both the Android app and ESP8266 communicate over HTTPS REST under your own Firebase Realtime Database URL (`https://<YOUR-FIREBASE-PROJECT>-default-rtdb.firebaseio.com`) scoped by a user-specific `SMD-*` API key:

```text
/apiKeys/<USER_API_KEY>/dispenser/<DEVICE_ID>/
├── status          # online, lastSeenMs, rtcTime, currentSlot, slotFilledMask, syncedAlarmCount, wifiRssi
├── medicines       # med1 (Slots 1–4), med2 (Slots 5–8), med3 (Slots 9–12): name, dosage, remainingQty, givenQty
├── alarms          # {alarmId}: medicineId, times[], quantity, enabled, skipDates[]
├── alarmsRevision  # Monotonic revision ensuring ESP8266 retains alarms until deleted on mobile
├── manualCommand   # One-tap "Drop 1 Pill" trigger (pending -> completed / failed)
└── history         # {eventId}: slotNumber, dispensedQty, source (rtc_alarm | manual_app), timestampMs
```

---

## Quick Start & Credential Safety

1. **Android Application (`./AndroidApp`):**
   - Place your own Firebase `google-services.json` inside `AndroidApp/app/` and configure your RTDB instance URL.
   - Build via Android Studio or run `./gradlew assembleDebug`.
   - Sign in, open **Settings → API Key Management**, and copy your generated `SMD-...` key.
2. **ESP8266 Firmware (`./SmartMedicineDispenser`):**
   - Install **RTClib**, **LiquidCrystal I2C**, and **ArduinoJson (v7+)** for **NodeMCU 1.0 (ESP-12E Module)**.
   - Set `WIFI_STA_SSID`, `WIFI_STA_PASS`, `FIREBASE_RTDB_URL`, and `USER_API_KEY` locally in `SmartMedicineDispenser/config.h` (or send `APIKEY SMD-...` over `115200`-baud Serial without reflashing).
   - **Never commit personal Wi-Fi passwords, private keystores, or live `SMD-*` keys to a public repository.**
3. **Documentation & CAD Cut-Sheets (`./doc`):**
   - See [`doc/README.md`](./doc/README.md) for the **IEEE Research Paper**, **Final Project Report**, **Final Presentation PPTX**, and **`3 mm` PVC centimeter blueprints**.
