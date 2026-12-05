# SmartMedicineDispenser — Dual-Servo (`360°` + `180°`) + RTC ESP8266 Firmware

Headless, battery-optimized C++ firmware for the **12-Slot (`3 Medicines × 4 Single-Pill Slots`, `30°` spacing) Automatic Medicine Dispenser**, built around **NodeMCU ESP8266**, **Servo 1 (`360°` continuous wheel rotation)**, **Servo 2 (`180°` slot open/close gate)**, **`DS3231` I²C RTC**, and a rechargeable **`3.7 V` Li-ion cell + `TP4056` charging module**, with all real-time status displayed on the **MediKit Android App**.

## Source Modules

- `SmartMedicineDispenser.ino` — Cooperative `loop()` and `115200`-baud Serial CLI for setup, slot testing, and `360°` servo timing calibration.
- `config.h` — Pin mappings (`D5` `360°` servo, `D7` `180°` servo, `D2/D1` `DS3231` I²C), servo pulse constants, `5 s` real-time sync interval, and credential placeholders.
- `dispenser_control.h` — Shortest-path `360°` compartment indexing (`±6` slots max) with active neutral stop (`1,500 µs`) + PWM auto-detach (zero idle creep / battery drain), paired with `180°` gate open (`110°`) and close (`0°`).
- `reminder_scheduler.h` — 12-bit `slotFilledMask` (`Slots 1–4` Med 1, `5–8` Med 2, `9–12` Med 3), multi-slot job queue, `YYYY-MM-DD` `skipDates`, and `2,048`-byte XOR-checksummed EEPROM (`0x4D56`) storing alarms, `msPerSlot` tune, and `SMD-*` API key permanently until deleted on mobile.
- `firebase_client.h` — Fast `5 s` + instant-on-drop HTTPS REST telemetry sync to `/apiKeys/<USER_API_KEY>/dispenser/<DEVICE_ID>/`.
- `rtc_manager.h` — `DS3231` I²C (`0x68`) `500 ms` polling and health monitor.

## Serial Monitor CLI (`115200` baud)

| Command | Description |
| :--- | :--- |
| `HELP` | Show all Serial commands |
| `STATUS` | Print RTC clock, Wi-Fi state, API key, current wheel slot, `360°` `ms/slot` tune, 12-slot mask & alarms |
| `APIKEY <SMD-...>` | Save permanent MediKit API key to EEPROM without reflashing |
| `JOG <+/-ms>` | Nudge `360°` servo (`+ms` CW / `-ms` CCW) to align **Slot 1** over the gate |
| `HOME` | Set current wheel position as **Slot 1 (Home)** |
| `TUNE <30..2000>` | Save exact milliseconds-per-slot (`30°`) for the `360°` servo in EEPROM |
| `SLOT <1..12>` | Rotate `360°` servo to physical Slot `1..12` and cycle `180°` gate |
| `DROP <1..3> [1..4]` | Dispense next loaded slot(s) for Medicine `1`, `2`, or `3` |
| `LOAD <1..3> <0..4>` | Set loaded pill slot count locally for Medicine `1..3` |
| `SYNC` | Trigger immediate real-time telemetry push to MediKit App |
| `RESET` | Clear today's triggered alarm bitmask |
| `SET YYYY-MM-DD HH:MM:SS` | Manually set `DS3231` RTC date and time |

## Compile Command

```bash
arduino-cli compile --warnings all --fqbn esp8266:esp8266:nodemcuv2 .
```

> **Security Note:** Replace `WIFI_STA_SSID`, `WIFI_STA_PASS`, `USER_API_KEY`, and `FIREBASE_RTDB_URL` with placeholders (`YOUR_WIFI_SSID`, `CHANGE_ME_USER_API_KEY`, `https://<YOUR-FIREBASE-PROJECT>-default-rtdb.firebaseio.com`) before pushing to a public repository.
