#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// Fallback GPIO definitions if board variant omits Dx macros
#ifndef D0
#define D0 16
#endif
#ifndef D1
#define D1 5
#endif
#ifndef D2
#define D2 4
#endif
#ifndef D3
#define D3 0
#endif
#ifndef D5
#define D5 14
#endif
#ifndef D7
#define D7 13
#endif

// -----------------------------------------------------------------------------
// Final Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E — Headless / App UI)
//   - DS3231 I2C Real-Time Clock     -> D2 (SDA), D1 (SCL)
//   - Servo 1 (360° Continuous)      -> D5 (GPIO 14) : Compartment wheel rotation
//   - Servo 2 (180° Positional)      -> D7 (GPIO 13) : Slot gate open / close
//   - Power Supply                   -> 3.7V Li-ion Cell + TP4056 Charging Module
//   - Real-Time Display              -> MediKit Android App via Firebase RTDB
// -----------------------------------------------------------------------------
constexpr uint8_t PIN_I2C_SDA      = D2; // GPIO 4  -> DS3231 RTC SDA
constexpr uint8_t PIN_I2C_SCL      = D1; // GPIO 5  -> DS3231 RTC SCL

constexpr uint8_t PIN_SERVO_ROTATE = D5; // GPIO 14 -> 360° Continuous Rotation Servo (Wheel)
constexpr uint8_t PIN_SERVO_GATE   = D7; // GPIO 13 -> 180° Positional Servo (Slot Open/Close)

// -----------------------------------------------------------------------------
// 12-Slot Rotary Wheel Layout (3 Medicines x 4 Single-Pill Slots = 30 deg/slot)
//   Medicine 1 -> Physical Slots 1..4  (Indices 0..3)
//   Medicine 2 -> Physical Slots 5..8  (Indices 4..7)
//   Medicine 3 -> Physical Slots 9..12 (Indices 8..11)
// -----------------------------------------------------------------------------
constexpr uint8_t NUM_MEDICINES      = 3;
constexpr uint8_t SLOTS_PER_MEDICINE = 4;
constexpr uint8_t NUM_SLOTS          = NUM_MEDICINES * SLOTS_PER_MEDICINE; // 12
constexpr uint8_t MAX_ALARMS         = 16;  // Up to 16 flattened daily alarm triggers
constexpr uint8_t MAX_SKIP_DATES     = 4;   // Up to 4 skip dates (YYYY-MM-DD) per alarm

// -----------------------------------------------------------------------------
// Dual-Servo Calibration (360° Wheel Servo + 180° Gate Servo)
//   - SERVO_360_MS_PER_SLOT can also be calibrated live over USB Serial:
//     send "TUNE <ms>" (saved permanently in EEPROM)
// -----------------------------------------------------------------------------
constexpr int SERVO_MIN_PULSE_US             = 500;
constexpr int SERVO_MAX_PULSE_US             = 2400;

constexpr int SERVO_360_STOP_US              = 1500;   // Neutral stop pulse for 360° servo
constexpr int SERVO_360_CW_US                = 1320;   // Gentle clockwise rotation speed
constexpr int SERVO_360_CCW_US               = 1680;   // Gentle counter-clockwise rotation speed
constexpr uint16_t DEFAULT_360_MS_PER_SLOT   = 165U;   // Default ms to rotate 1 slot (30 deg)
constexpr unsigned long ROTOR_BRAKE_MS       = 90UL;   // Neutral stop hold before detaching
constexpr unsigned long ROTOR_SETTLE_MS      = 220UL;  // Settle pause over drop slot

constexpr uint8_t GATE_CLOSED_ANGLE          = 0;      // 180° servo closed angle (blocks slot)
constexpr uint8_t GATE_OPEN_ANGLE            = 110;    // 180° servo open angle (releases pill)
constexpr unsigned long GATE_OPEN_HOLD_MS    = 950UL;  // Hold slot gate open for clean gravity drop
constexpr unsigned long GATE_CLOSE_SETTLE_MS = 450UL;  // Settle at 0° before detaching servo

// -----------------------------------------------------------------------------
// RTC & Scheduling Timing
// -----------------------------------------------------------------------------
constexpr uint8_t DS3231_I2C_ADDR            = 0x68;
constexpr unsigned long RTC_POLL_INTERVAL_MS = 500UL;
constexpr unsigned long SERIAL_BAUD_RATE     = 115200UL;
constexpr uint16_t DISPENSE_WINDOW_MINUTES   = 2;      // Trigger within 2 min of alarm HH:MM

// -----------------------------------------------------------------------------
// Wi-Fi & Real-Time Firebase RTDB Telemetry (MediKit Android App Display)
// -----------------------------------------------------------------------------
constexpr char WIFI_STA_SSID[]     = "YOUR_WIFI_SSID";
constexpr char WIFI_STA_PASS[]     = "YOUR_WIFI_PASSWORD";

constexpr char FIREBASE_RTDB_URL[] = "https://medkit-1-default-rtdb.firebaseio.com";
constexpr char FIREBASE_DB_AUTH[]  = "";

// Copy your permanent SMD-... API key from MediKit App -> Settings -> API Key Management
// (Or update anytime over USB Serial: APIKEY SMD-...)
constexpr char USER_API_KEY[]      = "CHANGE_ME_USER_API_KEY";
constexpr char DEVICE_ID[]         = "MEDI_001";

constexpr unsigned long FIREBASE_SYNC_INTERVAL_MS = 5000UL; // Fast 5s real-time telemetry to App
constexpr uint16_t HTTPS_TIMEOUT_MS               = 6000;

// -----------------------------------------------------------------------------
// EEPROM Persistence Settings
// -----------------------------------------------------------------------------
constexpr size_t EEPROM_SIZE    = 2048;
constexpr uint16_t EEPROM_MAGIC = 0x4D56; // "MV" (v6 Dual-Servo 360+180 + RTC + API Key)

#endif  // CONFIG_H
