# SmartMedicineDispenser Firmware (12-Slot 3×4 Wheel + API Key Telemetry)

NodeMCU ESP8266 firmware for the **12-slot PVC foam sheet rotary medicine dispenser** (`3 medicines × 4 single-pill slots`, `30°` clock-face spacing) using **NEMA 17 + A4988** (default) or **5V `28BYJ-48` + `ULN2003`**, a mandatory **`SG90` bottom drop-gate shutter**, **IR pill-drop sensor**, **DS3231 RTC**, **16×2 I²C LCD**, and **API-key-scoped Firebase Realtime Database HTTPS sync** (no paid Cloud Functions required).

## Files

- `SmartMedicineDispenser.ino` — Main non-blocking loop, optional `D3` button (`A4988` mode), and `115200`-baud Serial CLI (`HELP`, `STATUS`, `APIKEY <SMD-...>`, `DROP <med 1..3> [qty]`, `SLOT <1..12>`, `LOAD <med 1..3> <0..4>`, `STEP <+/-steps>`, `HOME`, `SYNC`, `RESET`, `SET YYYY-MM-DD HH:MM:SS`).
- `config.h` — `USE_ULN2003_28BYJ48` driver toggle (`0` = A4988, `1` = 28BYJ-48), pin mappings, `12`-slot constants, Wi-Fi credentials, `USER_API_KEY` (copied from MediKit App → Settings → API Key Management), and direct `FIREBASE_RTDB_URL` (`https://medkit-1-default-rtdb.firebaseio.com`, `DEVICE_ID = "MEDI_001"`).
- `dispenser_control.h` — Zero-drift rounded `30°` shortest-path indexing (`Slot 1..12`), live `currentSlotNumber()` telemetry, `SG90` bottom shutter (`0°` closed while rotating, `90°` open over target slot), IR drop verification with 1 retry, and `BC547` buzzer alarm.
- `reminder_scheduler.h` — 12-bit `slotFilledMask` (`Slots 1–4` = Med 1, `5–8` = Med 2, `9–12` = Med 3), multi-slot job queue, up to 16 daily RTC alarms with `skipDates` (`YYYY-MM-DD`), persistent `apiKey` + `syncedRevision` in checksummed EEPROM (`0x4D55`, `2048` bytes) retained permanently until deleted from mobile, and 12-event offline history queue.
- `firebase_client.h` — Direct RTDB `.json` HTTPS REST sync scoped under `/apiKeys/{USER_API_KEY}/dispenser/{DEVICE_ID}/` (revocation check, live telemetry heartbeat with `rtcTime`, `currentSlot`, `syncedAlarmCount`, `syncedRevision`, `wifiRssi`, RTC auto-sync, authoritative alarms + skip dates pull, remote `manualCommand` drop execution, and IR-verified history/analytics upload).
- `rtc_manager.h` — DS3231 I²C (`0x68`) initialization, 500 ms health checks, and timestamp validation.
- `lcd_manager.h` — Flicker-free `16×2` I²C (`0x27`) LCD status, moving/drop views, and reminders.

## Build Command

```powershell
arduino-cli compile --warnings all --fqbn esp8266:esp8266:nodemcuv2 .
```

See the [project root README](../README.md) for PVC foam sheet wheel dimensions, wiring, API-key RTDB schema, and Android app setup.
