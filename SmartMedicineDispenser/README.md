# SmartMedicineDispenser — NodeMCU ESP8266 Firmware

Non-blocking C++ firmware for the **12-Slot (`3 Medicines × 4 Single-Pill Slots`, `30°` spacing) Automatic Medicine Dispenser**, featuring selectable stepper drivers (`NEMA 17 + A4988` or `5V 28BYJ-48 + ULN2003`), an `SG90` bottom drop-gate shutter, active-`LOW` IR drop verification, `DS3231` RTC + checksummed EEPROM offline autonomy, and API-key-scoped Firebase Realtime Database sync.

## Source Modules

- `SmartMedicineDispenser.ino` — Cooperative `loop()`, optional `D3` button handler, and `115200`-baud Serial CLI.
- `config.h` — `USE_ULN2003_28BYJ48` driver selector (`0` or `1`), GPIO pinout, mechanical constants, and local placeholders (`WIFI_STA_SSID`, `WIFI_STA_PASS`, `FIREBASE_RTDB_URL`, `USER_API_KEY`, `DEVICE_ID`).
- `dispenser_control.h` — Zero-drift integer-rounded `30°` shortest-path indexing (`Slot 1..12`), `SG90` shutter (`0°` closed during travel, `90°` open at target), and `10 ms` debounced IR drop check with 1 automatic retry.
- `reminder_scheduler.h` — 12-bit `slotFilledMask` (`Slots 1–4` Med 1, `5–8` Med 2, `9–12` Med 3), multi-slot job queue, `YYYY-MM-DD` `skipDates`, and `2,048`-byte XOR-checksummed EEPROM (`0x4D55`) that retains alarms permanently until deleted on mobile.
- `firebase_client.h` — HTTPS REST client syncing `/apiKeys/<USER_API_KEY>/dispenser/<DEVICE_ID>/` (`status` telemetry, `medicines`, `alarms`, `manualCommand`, and offline-queued `history` uploads).
- `rtc_manager.h` — `DS3231` I²C (`0x68`) polling (`500 ms`) and bus health checks.
- `lcd_manager.h` — Shadow-buffered flicker-free `16×2` I²C (`0x27`) LCD status and reminder screens.

## Serial Monitor CLI (`115200` baud)

| Command | Description |
| :--- | :--- |
| `HELP` | List all available Serial commands |
| `STATUS` | Print RTC clock, Wi-Fi state, masked API key, current wheel slot, 12-slot bitmask, medicines & alarms |
| `APIKEY <SMD-...>` | Save permanent MediKit API key to EEPROM without reflashing |
| `DROP <1..3> [1..4]` | Dispense next loaded slot(s) for Medicine `1`, `2`, or `3` |
| `SLOT <1..12>` | Directly test physical Slot `1..12` |
| `LOAD <1..3> <0..4>` | Set loaded pill slot count locally for Medicine `1..3` |
| `STEP <+/-steps>` | Nudge stepper shaft during initial wheel calibration |
| `HOME` | Zero current wheel position as **Slot 1** |
| `SYNC` | Trigger immediate cloud sync & telemetry push |
| `RESET` | Clear today's triggered alarm bitmask |
| `SET YYYY-MM-DD HH:MM:SS` | Manually set `DS3231` RTC date and time |

## Compile & Flash

```bash
arduino-cli compile --warnings all --fqbn esp8266:esp8266:nodemcuv2 .
```

> **Security Note:** Keep `WIFI_STA_SSID`, `WIFI_STA_PASS`, `USER_API_KEY`, and `FIREBASE_RTDB_URL` set to placeholders (`YOUR_WIFI_SSID`, `CHANGE_ME_USER_API_KEY`, `https://<YOUR-FIREBASE-PROJECT>-default-rtdb.firebaseio.com`) before pushing changes to public Git repositories.
