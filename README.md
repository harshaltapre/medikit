# MediKit — IoT-Based Smart Medicine Reminder & Automatic Dispenser

A portable, battery-backed **8-Slot Customizable Automatic Medicine Dispenser** combining a **CAD-modeled 3D enclosure (`./cad`)**, **Dual-Servo (`360°` compartment wheel + `180°` drop gate)** actuation driven by a **position-aware, calibrated, bidirectional open-loop Finite State Machine (FSM)**, `DS3231` I²C RTC + checksummed EEPROM offline autonomy, a rechargeable **`3.7 V` `18650` Li-ion cell + `TP4056` + `MT3608` `5 V` boost** power stage, and the **Kotlin + Jetpack Compose MediKit Android App** acting as the complete **real-time display and controller**.

---

## 1. End-to-End Project Features

- **Headless Hardware + Real-Time Mobile Display:** Physical LED/LCD screens are omitted to eliminate idle backlight battery drain; the **MediKit Android App** displays live RTC time, last completed slot (`currentSlot`), `previousSlot`, `targetSlot`, wheel angle (`wheelAngleDeg`), FSM/gate state, pill stock, analytics, and drop logs in real time (`500 ms` Firebase command polling, `10 s` heartbeat, plus sub-second LAN HTTP `/drop` & `/status` on port `80`).
- **Position-Aware Bidirectional Dual-Servo (`360°` + `180°`) FSM:**
  - **Servo 1 (`360°` Continuous Rotation on `D5` / `GPIO14`):** Rotates the **8-slot (`45°` spacing, permanent `Slot 1 = 0°`..`Slot 8 = 315°` anticlockwise reference)** wheel along the **shortest signed angular path** (`±180°` max) using calibrated CW/CCW `writeMicroseconds()` pulses (`1100 µs` CW / `1900 µs` CCW / `1500 µs` neutral), direction-specific `ms/45°` timing (`250 ms/45°` + `70 ms` startup deadband), `90 ms` active neutral brake, and `160 ms` mechanical settling.
  - **Servo 2 (`180°` Positional Gate on `D7` / `GPIO13`):** Strictly interlocked with the wheel FSM—held **`CLOSED (90°)`** during boot and wheel travel, opens to **`0°`** for `950 ms` (with a gentle mid-open anti-jam wiggle at `380 ms`) only *after* wheel movement and position persistence complete, then closes (`90°`) and detaches PWM.
  - **Open-Loop Safety & Reboot Recovery:** Because no physical encoder or IR sensor is installed (`ENABLE_IR_SLOT_SENSOR 0`), the firmware persists `moveInProgress` and `gateInProgress` flags in EEPROM. Interrupted rotation boots to `POSITION_UNKNOWN` (requiring `HOME` or `SETPOS <1..8>`); interrupted gate actuation boots to `OUTCOME_UNKNOWN` (preventing blind duplicate dosing).
- **Network Timing Protection:** Blocking Firebase TLS/HTTPS calls are strictly inhibited (`mechanicalNetworkWindowAvailable()`) during active mechanical states so motor PWM timing is never starved or jittered.
- **Portable Rechargeable Power (`18650` Li-Ion + `TP4056` + `MT3608`):** Runs untethered on a `3.7 V` `18650` Li-ion cell managed by a `TP4056` charger/protector and boosted to `5.0 V` via `MT3608`.
- **Dual Offline Independence (Hardware + Phone):**
  - **Hardware Offline Mode:** Up to `16` alarms, `YYYY-MM-DD` `skipDates`, `8` customizable slots, calibration, and wheel position stay saved in `2,048`-byte XOR-checksummed EEPROM (`0x4D67`, `storageVersion = 2`, with automatic migration from `0x4D66` v1) and fire via the `DS3231` I²C RTC without internet.
  - **Mobile Offline Mode:** Active alarms are cached in `SharedPreferences` and restored across reboots via `BootReceiver` so Android `AlarmManager` notifications always fire on time.
- **Permanent `SMD-*` API-Key Cloud Sync:** Direct HTTPS REST synchronization over Firebase Realtime Database with safe API-key rotation and data migration.

---

## 2. Complete Android App Functionality (`./AndroidApp`)

| Screen / Module | Real-Time Functionality |
| :--- | :--- |
| **Welcome & Auth** | Google Sign-In & Email/Password login/registration; generates or retrieves the user's deterministic permanent **`SMD-*` API key**. |
| **Animated Navigation** | Custom **`CurvedBottomBar`** with flowing liquid water-wave animation across **Home**, **`+` (Set Alarm)**, and **Settings**. |
| **Home — Live Analytics** | Live **Online / Offline (`DS3231` RTC)** status pill + **Medicine Analytics** card (**Total Given**, **Remaining `/8`**, **Success %**, and per-medicine progress bars). |
| **Home — Dose & Wheel** | 7-day calendar strip, swipeable **To Take** cards, and **8-Slot Wheel (`Slots 1–8`)** cards showing live filled/empty slot states, one-tap **`Drop 1 Pill`** (LAN `/drop` with Firebase `manualCommand` fallback), and **`Edit / Load`**. |
| **Home — Alarms & Logs** | **Synced Alarms** list with enable/disable, delete (erases from ESP EEPROM via `alarmsRevision`), `ESP8266 EEPROM: N active` confirmation, and **Real-Time Pill Drop Logs**. |
| **`+` Set Alarm Screen** | Select target compartment (`Slot 1..8`) and medicine, set **Quantity per Alarm (`1–8` with matching-name fallback)**, add **multiple daily `HH:mm` times**, and toggle **`YYYY-MM-DD` Skip Dates**. |
| **Settings — Live Display** | **Real-Time Hardware Display** (`360° Rotor: Slot X/8 @ Y°`, `target`, `180° Gate State`, `DS3231 RTC Clock`, `ESP EEPROM Alarms`, `Wi-Fi RSSI`), **API Key Management** (`Show/Hide/Copy/Regenerate`), **Load All 8 Slots**, and **`Sync RTC`**. |
| **Background Alerts** | `AlarmScheduler` + `AlarmReceiver` + `BootReceiver` for exact daily dose alerts + **90-second Heartbeat Watchdog** notification if hardware Wi-Fi disconnects. |

---

## 3. Complete Hardware & Firmware Functionality (`./SmartMedicineDispenser`)

| Module / Subsystem | Hardware & Firmware Functionality |
| :--- | :--- |
| **NodeMCU ESP8266 (`ESP-12E`)** | Non-blocking `millis()`-based 20-state `DispenseState` FSM, `2,048`-byte XOR-checksummed EEPROM (`0x4D67` v2 with `0x4D66` v1 migration), local HTTP server (`/status`, `/drop`), and TLS-protected Firebase RTDB sync. |
| **Servo 1 (`360°` Continuous, `D5`)** | Shortest-path bidirectional rotation (`±180°` max) from permanent `Slot 1 = 0°`..`Slot 8 = 315°` reference, calibrated CW/CCW pulses (`1100/1900 µs`), `90 ms` neutral brake (`1500 µs`), `160 ms` settle, and `4500 ms` watchdog. |
| **Servo 2 (`180°` Positional, `D7`)** | Interlocked drop gate held **`CLOSED (90°)`** during boot and wheel travel, opened to **`0°`** for `950 ms` (with `380 ms` anti-jam wiggle) only after `PERSIST_POSITION`, then closed (`90°`) and detached. |
| **`DS3231` I²C RTC (`D1` / `D2`)** | `1000 ms` health-monitored timekeeping (`0x68`), `2-minute` alarm window, midnight `triggeredMask` rollover, and automatic clock drift sync (`> 60 s` delta vs. app `rtcSyncEpoch`). |
| **`3.7 V` Li-Ion + `TP4056` + `MT3608`** | Rechargeable `18650` battery cell with USB charging/protection (`TP4056`) and `5.0 V` regulated boost (`MT3608`). |
| **Serial Diagnostic CLI (`115200` baud)** | `HELP`, `STATUS`, `QUIET`, `APIKEY`, `DROP`, `SLOT`, `GOTO`, `ANGLES`, `TEACH`, `SETPOS`, `HOME`, `ANGLEDEFAULTS`, `GATE OPEN/CLOSE`, `TESTPIN`, `LOAD`, `NAME`, `JOG`, `TUNE`, `TUNECW`, `TUNECCW`, `STOPUS`, `SPEEDUS`, `STARTUP`, `SLOTDEG`, `GATEANGLES`, `DIR`, `CLEARFAULT`, `SYNC`, `RESET`, `FACTORY`, `SET`. |

---

## 4. Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E)

| Component / Module | Signal | NodeMCU Pin | ESP8266 GPIO | Notes |
| :--- | :--- | :---: | :---: | :--- |
| **Servo 1 (`360°` Continuous)** | PWM | `D5` | `GPIO 14` | 8-slot wheel rotation (`CW` / `CCW` / `STOP`) |
| **Servo 2 (`180°` Positional)** | PWM | `D7` | `GPIO 13` | Drop gate open (`0°`) & close (`90°`) |
| **DS3231 RTC Module** | `SDA` / `SCL` | `D2` / `D1` | `GPIO 4` / `GPIO 5` | I²C clock (`0x68`) with backup coin cell |
| **Reserved IR Marker Input** | Digital In | `D6` | `GPIO 12` | Disabled (`ENABLE_IR_SLOT_SENSOR 0`; no sensor installed) |
| **Li-Ion + `TP4056` + `MT3608`** | `5V` / `GND` | `VIN` / `GND` | Power Rail | `3.7 V` `18650` cell boosted to `5.0 V` |

---

## 5. Repository Structure

```text
.
├── README.md                              # Project features, app & dual-servo hardware overview
├── PIN_CONNECTIONS.md                     # Complete power, I2C, and servo pin-to-pin wiring guide
├── AndroidApp/                            # Kotlin + Jetpack Compose real-time mobile app
│   └── README.md                          # Android screens, build & Firebase setup guide
├── SmartMedicineDispenser/                # Single-file NodeMCU ESP8266 Dual-Servo + RTC sketch
│   ├── SmartMedicineDispenser.ino         # Position-aware FSM firmware (360° + 180° servos, RTC, EEPROM, RTDB)
│   └── secrets.example.h                  # Template Wi-Fi / Firebase / API-key configuration
├── cad/                                   # 3D CAD models (.step, .stl, .svg, .png) & generator scripts
└── doc/                                   # IEEE paper, Final Report, 50% Report, PPTX & wiring guide
    ├── README.md                          # Documentation index
    ├── PIN_CONNECTION_GUIDE.md            # Hardware wiring & pre-power checklist
    ├── Smart_Medicine_Dispenser_IEEE_Research_Paper.docx
    ├── Smart_Medicine_Reminder_Final_Project_Report.docx
    ├── Smart_Medicine_Reminder_50_Percent_Progress_Report.docx
    ├── Smart_Medicine_Reminder_Final_Presentation.pptx
    └── images/                            # Linked figure/photo slots for report & PPT
```

---

## 6. Sanitized Cloud Schema & Quick Start

Both the Android app and ESP8266 sync over HTTPS REST under your Firebase Realtime Database URL (`https://<YOUR-FIREBASE-PROJECT>-default-rtdb.firebaseio.com/apiKeys/<USER_API_KEY>/dispenser/<DEVICE_ID>/`):
- `status` (`online`, `lastSeenMs`, `rtcTime`, `rtcValid`, `dispensingState`, `slotFilledMask`, `currentSlot`, `previousSlot`, `targetSlot`, `wheelAngleDeg`, `positionConfidence`, `movementInProgress`, `fsmState`, `gateState`, `busy`, `lastResult`, `pillDeliveryVerified`, `syncedAlarmCount`, `syncedRevision`, `slotsRevision`, `wifiRssi`, `localIp`, `pendingOfflineEvents`)
- `slots/slot1..slot8` + `slotsRevision`, `alarms/{id}` + `alarmsRevision`, `manualCommand`, `history/{eventId}`, `tzOffsetSec`, and `rtcSyncEpoch`.

> **Credential Safety:** Keep `secrets.h` (`WIFI_STA_SSID`, `WIFI_STA_PASS`, `USER_API_KEY`, `FIREBASE_RTDB_URL`) and `google-services.json` private to your local environment.
