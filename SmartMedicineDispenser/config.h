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
#ifndef D4
#define D4 2
#endif
#ifndef D5
#define D5 14
#endif
#ifndef D6
#define D6 12
#endif
#ifndef D7
#define D7 13
#endif
#ifndef D8
#define D8 15
#endif

// -----------------------------------------------------------------------------
// Stepper Motor Driver Selection (Choose ONE matching your physical hardware)
//   0 = NEMA 17 + A4988 Driver (2 pins: D5 STEP, D6 DIR)  [Default — keeps D3 button]
//   1 = 28BYJ-48 (5V) + ULN2003 Driver (4 pins: D5, D6, D8, D3 — single 5V rail!)
// -----------------------------------------------------------------------------
#define USE_ULN2003_28BYJ48 0

// -----------------------------------------------------------------------------
// Hardware Pin Allocation (NodeMCU ESP8266 ESP-12E)
// -----------------------------------------------------------------------------
constexpr uint8_t PIN_I2C_SDA = D2;          // GPIO 4  -> DS3231 RTC & 16x2 LCD SDA
constexpr uint8_t PIN_I2C_SCL = D1;          // GPIO 5  -> DS3231 RTC & 16x2 LCD SCL

#if USE_ULN2003_28BYJ48
constexpr uint8_t PIN_ULN_IN1 = D5;          // GPIO 14 -> ULN2003 IN1
constexpr uint8_t PIN_ULN_IN2 = D6;          // GPIO 12 -> ULN2003 IN2
constexpr uint8_t PIN_ULN_IN3 = D8;          // GPIO 15 -> ULN2003 IN3 (keep LOW at boot)
constexpr uint8_t PIN_ULN_IN4 = D3;          // GPIO 0  -> ULN2003 IN4
constexpr bool HAS_ACK_BUTTON = false;
#else
constexpr uint8_t PIN_STEPPER_STEP = D5;     // GPIO 14 -> A4988 STEP
constexpr uint8_t PIN_STEPPER_DIR  = D6;     // GPIO 12 -> A4988 DIR
constexpr uint8_t PIN_BTN_ACK      = D3;     // GPIO 0  -> Acknowledge / Force Sync button
constexpr bool HAS_ACK_BUTTON      = true;
#endif

constexpr uint8_t PIN_SERVO_GATE = D7;       // GPIO 13 -> SG90 bottom drop-gate shutter
constexpr uint8_t PIN_IR_SENSOR  = D4;       // GPIO 2  -> IR pill-drop sensor (active LOW)
constexpr uint8_t PIN_BUZZER     = D0;       // GPIO 16 -> BC547 NPN base (via 1k resistor)

// -----------------------------------------------------------------------------
// 12-Slot PVC Rotary Wheel Layout (3 Medicines x 4 Single-Pill Slots = 30 deg/slot)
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
// Stepper Motor, SG90 Bottom Gate Shutter & IR Drop-Sensor Calibration
// -----------------------------------------------------------------------------
#if USE_ULN2003_28BYJ48
constexpr uint16_t STEPS_PER_REVOLUTION = 2048; // 28BYJ-48 full-step mode (4096 half-step)
constexpr unsigned long STEP_INTERVAL_MS = 3UL; // Smooth ~10 RPM torque on PVC wheel
#else
// For NEMA 17: 200 (full step), 800 (1/4 microstep), or 1600 (1/8 microstep: MS1+MS2 HIGH)
constexpr uint16_t STEPS_PER_REVOLUTION = 200;
constexpr unsigned int STEP_PULSE_US     = 1200;
constexpr unsigned long STEP_INTERVAL_MS = 4UL; // Gentle rotation so pills don't bounce
#endif

constexpr unsigned long STEPPER_SETTLE_MS = 220UL;

constexpr uint8_t MAX_ATTEMPTS_PER_SLOT = 2;    // Retry shutter pulse if IR misses drop
constexpr uint8_t GATE_CLOSED_ANGLE     = 0;    // SG90 shutter closed (MUST stay closed while rotating!)
constexpr uint8_t GATE_OPEN_ANGLE       = 90;   // SG90 shutter open over drop hole
constexpr unsigned long GATE_OPEN_DURATION_MS     = 1200UL;
constexpr unsigned long GATE_EARLY_CLOSE_DELAY_MS = 120UL;
constexpr unsigned long SERVO_SETTLE_DURATION_MS  = 450UL;
constexpr unsigned long RETRY_PAUSE_MS            = 350UL;
constexpr int SERVO_MIN_PULSE_US = 500;
constexpr int SERVO_MAX_PULSE_US = 2400;

constexpr uint8_t IR_ACTIVE_STATE          = LOW;
constexpr unsigned long IR_DEBOUNCE_MS     = 10UL;
constexpr unsigned long IR_RETRIGGER_MS    = 150UL;

// -----------------------------------------------------------------------------
// Scheduling, Buzzer & Button Timing
// -----------------------------------------------------------------------------
constexpr unsigned long SERIAL_BAUD_RATE     = 115200UL;
constexpr uint16_t DISPENSE_WINDOW_MINUTES   = 2;       // Trigger within 2 min of alarm HH:MM
constexpr unsigned long REMINDER_TIMEOUT_MS  = 300000UL;// Auto-silence buzzer after 5 min

constexpr unsigned long BUZZER_ON_MS         = 300UL;
constexpr unsigned long BUZZER_OFF_MS        = 700UL;

constexpr unsigned long BTN_BOOT_GUARD_MS    = 2000UL;
constexpr unsigned long BTN_DEBOUNCE_MS      = 50UL;
constexpr unsigned long BTN_LONG_PRESS_MS    = 2000UL;

// -----------------------------------------------------------------------------
// I2C & 16x2 LCD Configuration
// -----------------------------------------------------------------------------
constexpr uint8_t DS3231_I2C_ADDR         = 0x68;
constexpr uint8_t LCD_I2C_ADDR            = 0x27;
constexpr uint8_t LCD_COLS                = 16;
constexpr uint8_t LCD_ROWS                = 2;
constexpr unsigned long RTC_POLL_INTERVAL_MS = 500UL;

// -----------------------------------------------------------------------------
// Wi-Fi & Direct Firebase Realtime Database Configuration (API Key Telemetry)
// -----------------------------------------------------------------------------
constexpr char WIFI_STA_SSID[]     = "YOUR_WIFI_SSID";
constexpr char WIFI_STA_PASS[]     = "YOUR_WIFI_PASSWORD";

constexpr char FIREBASE_RTDB_URL[] = "https://medkit-1-default-rtdb.firebaseio.com";
constexpr char FIREBASE_DB_AUTH[]  = "";         // Optional legacy DB secret (leave empty for open dev rules)

// Copy your permanent SMD-... API key from MediKit App -> Settings -> API Key Management
// (You can also set/update it at runtime over USB Serial: APIKEY SMD-...)
constexpr char USER_API_KEY[]      = "CHANGE_ME_USER_API_KEY";
constexpr char DEVICE_ID[]         = "MEDI_001"; // Matches MediKit Android App Device ID

constexpr unsigned long FIREBASE_SYNC_INTERVAL_MS = 15000UL; // Poll RTDB & send telemetry every 15 s
constexpr uint16_t HTTPS_TIMEOUT_MS               = 6000;

// -----------------------------------------------------------------------------
// EEPROM Persistence Settings
// -----------------------------------------------------------------------------
constexpr size_t EEPROM_SIZE    = 2048;
constexpr uint16_t EEPROM_MAGIC = 0x4D55; // "MU" (v5 12-Slot 3x4 Wheel + API Key + Alarm Revision)

#endif  // CONFIG_H
