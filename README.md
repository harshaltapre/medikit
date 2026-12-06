# MediKit — IoT-Based Smart Medicine Reminder & Automatic Dispenser

A portable, battery-backed **12-Slot (`3 Medicines × 4 Single-Pill Slots`) Automatic Medicine Dispenser** combining a minimal **`3 mm` (`0.3 cm`) PVC foam board** enclosure, **Dual-Servo (`360°` compartment rotation + `180°` slot open/close)** actuation, `DS3231` RTC + checksummed EEPROM offline autonomy, a rechargeable **`3.7 V` Li-ion cell + `TP4056` charging module**, and the **Kotlin + Jetpack Compose MediKit Android App** acting as the complete **real-time display**.

---

## 1. End-to-End Project Features

- **Minimal Headless Hardware + Real-Time Mobile Display:** Physical LED/LCD screens are omitted to eliminate idle backlight battery drain; the **MediKit Android App** displays live RTC time, current compartment slot, servo state, pill stock, analytics, and drop logs in real time (`5 s` telemetry + instant sub-second push on every drop).
- **Dual-Servo (`360°` + `180°`) Jam-Free Mechanism:**
  - **Servo 1 (`360°` Continuous Rotation on `D5`):** Rotates the `12-slot` (`3 × 4`, `30°` spacing, **1 pill per slot**) wheel along the shortest path (`≤ 6` slots), applies an active stop brake, and detaches PWM when idle so the `360°` servo never creeps.
  - **Servo 2 (`180°` Positional on `D7`):** Holds the drop slot strictly **`CLOSED (0°)`** during wheel travel, opens (`110°`) over the settled target compartment to release 1 pill, then closes and detaches to conserve battery charge.
- **Portable Rechargeable Power (`Li-Ion` + `TP4056`):** Runs untethered on a single `3.7 V` `18650` Li-ion battery cell managed by a `TP4056` USB charging and protection module (with `5 V` boost), keeping schedules active during AC power cuts.
- **Dual Offline Independence (Hardware + Phone):**
  - **Hardware Offline Mode:** Synchronized alarms and `YYYY-MM-DD` `skipDates` stay permanently recorded in `2,048`-byte XOR-checksummed EEPROM (`0x4D56`) and fire via the `DS3231` I²C RTC without internet—until explicitly deleted from the mobile app.
  - **Mobile Offline Mode:** Active alarms are cached in `SharedPreferences` and restored across reboots via `BootReceiver` so Android `AlarmManager` notifications always fire on time.
- **Permanent `SMD-*` API-Key Cloud Sync (Zero Paid Cloud Functions):** Direct HTTPS REST synchronization over Firebase Realtime Database with safe API-key rotation and data migration.

---

## 2. Complete Android App Functionality (`./AndroidApp`)

| Screen / Module | Real-Time Functionality |
| :--- | :--- |
| **Welcome & Auth** | Google Sign-In & Email/Password login/registration; generates or retrieves the user's deterministic permanent **`SMD-*` API key**. |
| **Animated Navigation** | Custom **`CurvedBottomBar`** with flowing liquid water-wave animation across **Home**, **`+` (Set Alarm)**, and **Settings**. |
| **Home — Live Analytics** | Live **Online / Offline (`DS3231` RTC)** status pill + **Medicine Analytics** card (**Total Given**, **Remaining `/12`**, **Success %**, and per-medicine progress bars). |
| **Home — Dose & Wheel** | 7-day calendar strip, swipeable **To Take** cards, and **12-Slot Wheel (`3 × 4`)** cards showing live filled/empty slot dots (`1..12`), one-tap **`Drop 1 Pill`** (`manualCommand`), and **`Edit / Load`** (`0–4` slots). |
| **Home — Alarms & Logs** | **Synced Alarms** list with `MediKitIconSwitch` enable/disable, delete (erases from ESP EEPROM via `alarmsRevision`), `ESP8266 EEPROM: N active` confirmation, and **Real-Time Pill Drop Logs**. |
| **`+` Set Alarm Screen** | Select strictly from the **3 registered medicines**, set **Quantity per Alarm (`1–4`)**, add **multiple daily `HH:mm` times**, and toggle **`YYYY-MM-DD` Skip Dates**. |
| **Settings — Live Display** | **Real-Time Hardware Display** (`360° Rotor: Slot X/12`, `180° Gate State`, `DS3231 RTC Clock`, `ESP EEPROM Alarms`, `Li-ion + TP4056`, `Wi-Fi RSSI`), **API Key Management** (`Show/Hide/Copy/Regenerate`), **Load All 12 Slots**, and **`Sync RTC`**. |
| **Background Alerts** | `AlarmScheduler` + `AlarmReceiver` + `BootReceiver` for exact daily dose alerts + **90-second Heartbeat Watchdog** notification if hardware Wi-Fi disconnects. |

---

## 3. Complete Hardware & Firmware Functionality (`./SmartMedicineDispenser`)

| Module / Subsystem | Hardware & Firmware Functionality |
| :--- | :--- |
| **NodeMCU ESP8266 (`ESP-12E`)** | Non-blocking C++ cooperative scheduler, `2,048`-byte XOR-checksummed EEPROM (`0x4D56`), and `5 s` + instant-on-drop HTTPS telemetry sync. |
| **Servo 1 (`360°` Continuous, `D5`)** | Shortest-path bidirectional compartment rotation (`±6` slots max), `90 ms` neutral brake (`1,500 µs`), auto-detach idle power saving, and runtime `TUNE <ms>` calibration stored in EEPROM. |
| **Servo 2 (`180°` Positional, `D7`)** | Slot drop gate held at `0°` during wheel travel, opened (`110°` for `950 ms`) after `220 ms` rotor settle, returned to `0°`, and detached when idle. |
| **`DS3231` I²C RTC (`D1` / `D2`)** | `500 ms` health-monitored timekeeping (`0x68`), `2-minute` alarm window, midnight `triggeredMask` rollover, and automatic clock drift sync (`> 90 s` delta vs. phone `rtcSyncEpoch`). |
| **`3.7 V` Li-Ion + `TP4056`** | Portable rechargeable `18650` battery cell with USB charging, over-charge/discharge protection, and `5 V` rail supply. |
| **12-Command Serial CLI** | `115200`-baud USB calibration & test interface: `HELP`, `STATUS`, `APIKEY`, `DROP`, `SLOT`, `LOAD`, `JOG`, `TUNE`, `HOME`, `SYNC`, `RESET`, `SET`. |

---

## 4. Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E)

| Component / Module | Signal | NodeMCU Pin | ESP8266 GPIO | Notes |
| :--- | :--- | :---: | :---: | :--- |
| **Servo 1 (`360°` Continuous)** | PWM | `D5` | GPIO 14 | Compartment wheel rotation (`CW` / `CCW` / `STOP`) |
| **Servo 2 (`180°` Positional)** | PWM | `D7` | GPIO 13 | Slot open (`110°`) & close (`0°`) gate |
| **DS3231 RTC Module** | `SDA` / `SCL` | `D2` / `D1` | GPIO 4 / 5 | I²C clock (`0x68`) with backup coin cell |
| **Li-Ion Cell + `TP4056`** | `5V` / `GND` | `VIN` / `GND` | Power Rail | Rechargeable `3.7 V` cell + USB charging & `5 V` boost |

---

## 5. Repository Structure

```text
.
├── README.md                              # Project features, app & dual-servo hardware overview
├── AndroidApp/                            # Kotlin + Jetpack Compose real-time mobile app
│   └── README.md                          # Android screens, build & Firebase setup guide
├── SmartMedicineDispenser/                # Single-file NodeMCU ESP8266 Dual-Servo + RTC sketch
│   ├── SmartMedicineDispenser.ino         # All-in-one firmware (360° + 180° servos, RTC, EEPROM, RTDB)
│   └── README.md                          # Pinout, calibration & Serial CLI guide
└── doc/                                   # IEEE paper, Final Report, 17-slide PPTX & CAD
    ├── README.md                          # Documentation index
    ├── Smart_Medicine_Dispenser_IEEE_Research_Paper.docx
    ├── Smart_Medicine_Reminder_Final_Project_Report.docx
    ├── Smart_Medicine_Reminder_Final_Presentation.pptx
    ├── pvc_3mm_design/                    # 3 mm (0.3 cm) PVC exploded & cm cut-sheets
    └── images/                            # Linked figure/photo slots for report & PPT
```

---

## 6. Sanitized Cloud Schema & Quick Start

Both the Android app and ESP8266 sync over HTTPS REST under your own Firebase Realtime Database URL (`https://<YOUR-FIREBASE-PROJECT>-default-rtdb.firebaseio.com/apiKeys/<USER_API_KEY>/dispenser/<DEVICE_ID>/`):
- `status` (`online`, `lastSeenMs`, `rtcTime`, `currentSlot`, `slotFilledMask`, `syncedAlarmCount`, `syncedRevision`, `wifiRssi`)
- `medicines/med1..med3`, `alarms/{id}` + `alarmsRevision`, `manualCommand`, and `history/{eventId}`.

> **Credential Safety:** Keep `WIFI_STA_SSID`, `WIFI_STA_PASS`, `USER_API_KEY`, `FIREBASE_RTDB_URL`, and `google-services.json` private to your local environment before pushing to a public repository.
