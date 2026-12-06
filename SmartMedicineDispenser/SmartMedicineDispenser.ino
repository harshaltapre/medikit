/*
 * =============================================================================
 * MediKit — Smart Medicine Reminder & Automatic Dispenser (Optimized Firmware)
 * =============================================================================
 * Hardware:
 *   - NodeMCU ESP8266 (ESP-12E / CP2102)
 *   - Servo 1 (360° Continuous Rotation) -> D5 (GPIO 14) : Compartment wheel
 *   - Servo 2 (180° Positional)          -> D7 (GPIO 13) : Lid / Slot gate
 *   - DS3231 I2C Real-Time Clock (0x68)  -> D2 (SDA), D1 (SCL), 3V3, GND
 *   - Power                              -> 3.7V 18650 + TP4056 + 5V Boost
 *   - Real-Time Display                  -> MediKit Android App via Firebase RTDB
 *
 * Arduino IDE Board Settings (NodeMCU 1.0 ESP-12E):
 *   - Board          : NodeMCU 1.0 (ESP-12E Module)
 *   - Upload Speed   : 115200
 *   - CPU Frequency  : 80 MHz
 *   - Flash Size     : 4MB (FS:2MB OTA:~1019KB)
 *   - Serial Monitor : 115200 baud, Newline (or Both NL & CR)
 *
 * Required Libraries (Library Manager):
 *   1. RTClib (by Adafruit)
 *   2. ArduinoJson (v7+)
 * =============================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <Servo.h>
#include <EEPROM.h>
#include <RTClib.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <ArduinoJson.h>
#include <stddef.h>
extern "C" {
#include "user_interface.h"
}

// =============================================================================
// 1. USER CONFIGURATION (Edit Wi-Fi & API Key Here — or set APIKEY via Serial)
// =============================================================================
constexpr char WIFI_STA_SSID[]     = "YOUR_WIFI_SSID";
constexpr char WIFI_STA_PASS[]     = "YOUR_WIFI_PASSWORD";

constexpr char FIREBASE_RTDB_URL[] = "https://medkit-1-default-rtdb.firebaseio.com";
constexpr char FIREBASE_DB_AUTH[]  = "";

// Paste your permanent SMD-... key from MediKit App -> Settings -> API Key Management
// (Or type "APIKEY SMD-..." in 115200-baud Serial Monitor anytime without reflashing)
constexpr char USER_API_KEY[]      = "CHANGE_ME_USER_API_KEY";
constexpr char DEVICE_ID[]         = "MEDI_001";

// =============================================================================
// 2. HARDWARE PINS & CONSTANTS (Explicit ESP8266 GPIOs — works on BOTH
//    "NodeMCU 1.0 (ESP-12E)" AND "Generic ESP8266 Module (DOUT)")
// =============================================================================
// IMPORTANT: Never use LED_BUILTIN directly! On "Generic ESP8266 Module",
// LED_BUILTIN maps to GPIO 1 (UART0 TX), which breaks Serial Monitor output!
constexpr uint8_t PIN_I2C_SDA      = 4;  // NodeMCU D2 (GPIO 4)  -> DS3231 RTC SDA
constexpr uint8_t PIN_I2C_SCL      = 5;  // NodeMCU D1 (GPIO 5)  -> DS3231 RTC SCL
constexpr uint8_t PIN_SERVO_ROTATE = 14; // NodeMCU D5 (GPIO 14) -> 360° Wheel Servo
constexpr uint8_t PIN_SERVO_GATE   = 13; // NodeMCU D7 (GPIO 13) -> 180° Lid/Slot Servo
constexpr uint8_t PIN_STATUS_LED   = 2;  // NodeMCU D4 (GPIO 2)  -> ESP-12E Blue LED (Active LOW)

constexpr uint8_t NUM_MEDICINES      = 3;
constexpr uint8_t SLOTS_PER_MEDICINE = 4;
constexpr uint8_t NUM_SLOTS          = NUM_MEDICINES * SLOTS_PER_MEDICINE; // 12 slots (3x4)
constexpr uint8_t MAX_ALARMS         = 16;
constexpr uint8_t MAX_SKIP_DATES     = 4;
constexpr uint8_t MAX_SLOT_JOBS      = 12;
constexpr uint8_t MAX_PENDING_EVENTS = 12;

// Servo Calibration (360° Wheel Servo + 180° Gate Servo)
constexpr int SERVO_MIN_PULSE_US             = 500;
constexpr int SERVO_MAX_PULSE_US             = 2400;
constexpr int SERVO_360_STOP_US              = 1500; // Neutral stop for 360° servo
constexpr int SERVO_360_CW_US                = 1320; // Clockwise rotation speed
constexpr int SERVO_360_CCW_US               = 1680; // Counter-clockwise rotation speed
constexpr uint16_t DEFAULT_360_MS_PER_SLOT   = 165U; // Tune live via Serial: TUNE <ms>
constexpr unsigned long ROTOR_BRAKE_MS       = 90UL;
constexpr unsigned long ROTOR_SETTLE_MS      = 220UL;

constexpr uint8_t GATE_CLOSED_ANGLE          = 0;    // 180° gate CLOSED (0°)
constexpr uint8_t GATE_OPEN_ANGLE            = 110;  // 180° gate OPEN (110°)
constexpr unsigned long GATE_OPEN_HOLD_MS    = 950UL;
constexpr unsigned long GATE_CLOSE_SETTLE_MS = 450UL;

// Timing, Memory & Cloud Constants
constexpr uint8_t DS3231_I2C_ADDR                  = 0x68;
constexpr unsigned long SERIAL_BAUD_RATE           = 115200UL;
constexpr unsigned long RTC_POLL_INTERVAL_MS       = 1000UL;
constexpr unsigned long HEARTBEAT_LOG_INTERVAL_MS  = 10000UL;
constexpr unsigned long FIREBASE_SYNC_INTERVAL_MS  = 5000UL;
constexpr unsigned long HISTORY_RETRY_INTERVAL_MS  = 1000UL;
constexpr uint16_t DISPENSE_WINDOW_MINUTES         = 2U;
constexpr uint16_t HTTPS_TIMEOUT_MS                = 6000U;
constexpr uint32_t MIN_TLS_FREE_HEAP               = 18000UL;
constexpr size_t EEPROM_SIZE                       = 2048U;
constexpr uint16_t EEPROM_MAGIC                    = 0x4D56U;

// =============================================================================
// 3. DATA STRUCTURES & GLOBAL STATE (Minimized RAM, Zero Risky Global Ctors)
// =============================================================================
struct MedicineData {
  char name[20];
  uint8_t remainingQty; // 0..4
  uint16_t givenQty;    // Total pills dispensed (analytics)
};

struct AlarmEntry {
  char alarmKey[24];
  uint8_t medicineId;   // 1..3
  uint8_t hour;         // 0..23
  uint8_t minute;       // 0..59
  uint8_t quantity;     // 1..4
  uint8_t enabled;      // 0 or 1
  uint8_t skipCount;    // 0..MAX_SKIP_DATES
  char skipDates[MAX_SKIP_DATES][11]; // "YYYY-MM-DD"
};

struct PersistedState {
  uint16_t magic;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint16_t slotFilledMask; // 12 bits: bit 0 = Slot 1 ... bit 11 = Slot 12
  uint16_t triggeredMask;  // 16 bits for daily alarm deduplication
  uint16_t servoMsPerSlot; // 360° servo calibration (ms per 30° slot)
  uint8_t alarmCount;
  uint32_t syncedRevision; // Confirms latest mobile alarm sync revision
  char apiKey[32];         // Permanent user API key ("SMD-...")
  MedicineData medicines[NUM_MEDICINES];
  AlarmEntry alarms[MAX_ALARMS];
  uint8_t checksum;
};
static_assert(sizeof(PersistedState) <= EEPROM_SIZE, "PersistedState exceeds EEPROM_SIZE");

struct SlotJob {
  uint8_t slotIdx; // 0..11
  uint8_t medIdx;  // 0..2
  char source[16];
};

struct PendingHistoryEvent {
  uint8_t medicineId;
  char medicineName[20];
  uint8_t slotNumber;
  uint8_t scheduledQty;
  uint8_t dispensedQty;
  char source[16];
  char status[16];
  char dateStr[16];
  uint32_t epochSec;
};

enum ServoState : uint8_t {
  SERVO_IDLE = 0,
  SERVO_ROTATING,
  SERVO_ROTOR_BRAKE,
  SERVO_ROTOR_SETTLE,
  SERVO_GATE_OPEN,
  SERVO_GATE_CLOSING,
  SERVO_DONE
};

// Hardware & Runtime Globals
RTC_DS3231 rtc;
uint32_t rtcUnixTime = 1796428800UL; // 2026-12-05 00:00:00 UTC fallback
bool i2cBusReady = false;
bool rtcHealthy = false;
unsigned long lastRtcPollMs = 0;

DateTime currentRtcNow() {
  return DateTime(rtcUnixTime);
}

Servo rotorServo; // 360° continuous rotation servo (D5)
Servo gateServo;  // 180° positional gate servo (D7)
ServoState servoState = SERVO_IDLE;
uint8_t currentSlotIdx = 0;
int8_t activeSlot = -1;
unsigned long rotationDurationMs = 0;
unsigned long servoStateMs = 0;

PersistedState state{};
AlarmEntry parsedAlarmsScratch[MAX_ALARMS]{}; // Kept global to protect 4 KB ESP8266 stack

SlotJob jobQueue[MAX_SLOT_JOBS]{};
uint8_t jobHead = 0, jobTail = 0, jobCount = 0;
SlotJob activeJob{};

PendingHistoryEvent eventQueue[MAX_PENDING_EVENTS]{};
uint8_t eventHead = 0, eventTail = 0, eventCount = 0;

// Shared static buffers for zero-fragmentation HTTP/JSON formatting
char urlBuf[256];
char jsonBuf[384];

bool wifiConfigured = false;
bool wifiWasConnected = false;
bool forceCloudSync = false;
bool apiKeyRevoked = false;
bool serialHeartbeatEnabled = true;
unsigned long lastCloudSyncMs = 0;
unsigned long lastHistoryPushMs = 0;
unsigned long lastHeartbeatLogMs = 0;
unsigned long lastLedMs = 0;
bool ledState = false;
char lastManualCmdId[32]{};

char serialLine[96];
size_t serialLen = 0;

// =============================================================================
// 4. UTILITIES & STATUS LED HEARTBEAT
// =============================================================================
void setStatusLed(bool on) {
  ledState = on;
  digitalWrite(PIN_STATUS_LED, on ? LOW : HIGH); // NodeMCU LED_BUILTIN is active LOW
}

void blinkStartupLed() {
  pinMode(PIN_STATUS_LED, OUTPUT);
  for (uint8_t i = 0; i < 3; ++i) {
    setStatusLed(true);
    delay(80);
    setStatusLed(false);
    delay(80);
  }
}

void updateStatusLed() {
  unsigned long nowMs = millis();
  if (servoState != SERVO_IDLE) {
    // Fast blink while actively dispensing
    if (nowMs - lastLedMs >= 150UL) {
      lastLedMs = nowMs;
      setStatusLed(!ledState);
    }
    return;
  }
  // Idle heartbeat: 60 ms flash every 2000 ms (proves MCU is alive even without Serial)
  unsigned long interval = ledState ? 60UL : 1940UL;
  if (nowMs - lastLedMs >= interval) {
    lastLedMs = nowMs;
    setStatusLed(!ledState);
  }
}

void escapeJsonString(const char* src, char* dst, size_t dstSize) {
  if (!dst || dstSize == 0) return;
  size_t out = 0;
  for (size_t i = 0; src && src[i] != '\0' && (out + 2) < dstSize; ++i) {
    char c = src[i];
    if (c == '"' || c == '\\') {
      dst[out++] = '\\';
      dst[out++] = c;
    } else if (static_cast<uint8_t>(c) >= 0x20U) {
      dst[out++] = c;
    }
  }
  dst[out] = '\0';
}

// =============================================================================
// 5. EEPROM PERSISTENCE HELPERS (Single Buffer, XOR Checksummed)
// =============================================================================
uint8_t computeChecksum(const PersistedState& s) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&s);
  uint8_t sum = 0x5AU;
  for (size_t i = 0; i < offsetof(PersistedState, checksum); ++i) {
    sum ^= bytes[i];
  }
  return sum;
}

bool isValidState(const PersistedState& s) {
  return s.magic == EEPROM_MAGIC &&
         s.checksum == computeChecksum(s) &&
         s.alarmCount <= MAX_ALARMS &&
         s.servoMsPerSlot >= 30U && s.servoMsPerSlot <= 2000U &&
         s.year >= 2024U && s.year <= 2099U &&
         s.month >= 1U && s.month <= 12U &&
         s.day >= 1U && s.day <= 31U;
}

void recomputeRemainingCounts() {
  for (uint8_t m = 0; m < NUM_MEDICINES; ++m) {
    uint8_t cnt = 0;
    uint8_t start = m * SLOTS_PER_MEDICINE;
    for (uint8_t off = 0; off < SLOTS_PER_MEDICINE; ++off) {
      if ((state.slotFilledMask & (1U << (start + off))) != 0) ++cnt;
    }
    state.medicines[m].remainingQty = cnt;
  }
}

void saveState() {
  state.magic = EEPROM_MAGIC;
  state.checksum = computeChecksum(state);
  EEPROM.put(0, state);
  EEPROM.commit();
  yield();
}

void initDefaultState() {
  DateTime seed = rtcHealthy ? currentRtcNow() : DateTime(2026, 12, 5, 0, 0, 0);
  memset(&state, 0, sizeof(state));
  state.magic = EEPROM_MAGIC;
  state.year = seed.year();
  state.month = seed.month();
  state.day = seed.day();
  state.slotFilledMask = 0x0FFFU; // All 12 slots loaded by default
  state.triggeredMask = 0;
  state.servoMsPerSlot = DEFAULT_360_MS_PER_SLOT;
  state.syncedRevision = 0;
  snprintf(state.apiKey, sizeof(state.apiKey), "%s", USER_API_KEY);

  snprintf(state.medicines[0].name, sizeof(MedicineData::name), "Paracetamol");
  snprintf(state.medicines[1].name, sizeof(MedicineData::name), "Probiotic");
  snprintf(state.medicines[2].name, sizeof(MedicineData::name), "Vitamin D3");
  recomputeRemainingCounts();
  state.alarmCount = 0;
  saveState();
}

void loadState() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.get(0, state);
  if (isValidState(state)) {
    recomputeRemainingCounts();
    Serial.print(F("[EEPROM] Loaded (mask=0x"));
    Serial.print(state.slotFilledMask, HEX);
    Serial.print(F(", alarms="));
    Serial.print(state.alarmCount);
    Serial.print(F(", tune="));
    Serial.print(state.servoMsPerSlot);
    Serial.println(F(" ms/slot)"));
  } else {
    Serial.println(F("[EEPROM] Initializing default 12-slot Dual-Servo state."));
    initDefaultState();
  }
}

const char* activeApiKey() {
  if (state.apiKey[0] != '\0' && strcmp(state.apiKey, "CHANGE_ME_USER_API_KEY") != 0) {
    return state.apiKey;
  }
  return USER_API_KEY;
}

// =============================================================================
// 6. DS3231 REAL-TIME CLOCK (I2C: D2 SDA, D1 SCL — Hang-Safe Pre-Check)
// =============================================================================
bool isValidDateTime(const DateTime& dt) {
  return dt.year() >= 2024U && dt.year() <= 2099U &&
         dt.month() >= 1U && dt.month() <= 12U &&
         dt.day() >= 1U && dt.day() <= 31U &&
         dt.hour() < 24U && dt.minute() < 60U && dt.second() < 60U;
}

bool isRtcBusPresent() {
  if (!i2cBusReady) return false;
  Wire.beginTransmission(DS3231_I2C_ADDR);
  return Wire.endTransmission() == 0;
}

void pollRtcNow() {
  if (!isRtcBusPresent()) {
    if (rtcHealthy) Serial.println(F("[RTC] Lost I2C communication with DS3231."));
    rtcHealthy = false;
    return;
  }
  DateTime cand = rtc.now();
  if (!isValidDateTime(cand)) {
    rtcHealthy = false;
    return;
  }
  if (!rtcHealthy) Serial.println(F("[RTC] DS3231 online."));
  rtcUnixTime = cand.unixtime();
  rtcHealthy = true;
}

void initRtc() {
  // Verify SDA/SCL are not shorted LOW before starting I2C (prevents bus lockups)
  pinMode(PIN_I2C_SDA, INPUT_PULLUP);
  pinMode(PIN_I2C_SCL, INPUT_PULLUP);
  delay(5);
  if (digitalRead(PIN_I2C_SDA) == LOW || digitalRead(PIN_I2C_SCL) == LOW) {
    i2cBusReady = false;
    rtcHealthy = false;
    Serial.println(F("[RTC] WARNING: D2(SDA) or D1(SCL) stuck LOW — check RTC wiring! Skipping I2C."));
    return;
  }

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setClock(100000UL);
  Wire.setClockStretchLimit(1500U);
  i2cBusReady = true;
  yield();

  if (!isRtcBusPresent() || !rtc.begin()) {
    rtcHealthy = false;
    Serial.println(F("[RTC] DS3231 not detected on D2(SDA)/D1(SCL) — continuing without RTC."));
    return;
  }
  if (rtc.lostPower()) {
    Serial.println(F("[RTC] Lost power — setting clock to compile time."));
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  lastRtcPollMs = millis() - RTC_POLL_INTERVAL_MS;
  pollRtcNow();
}

void updateRtc() {
  if (!i2cBusReady) return;
  unsigned long nowMs = millis();
  if (nowMs - lastRtcPollMs >= RTC_POLL_INTERVAL_MS) {
    lastRtcPollMs = nowMs;
    pollRtcNow();
  }
}

bool setRtcDateTime(const DateTime& dt) {
  if (!isValidDateTime(dt) || !isRtcBusPresent()) return false;
  rtc.adjust(dt);
  rtcUnixTime = dt.unixtime();
  rtcHealthy = true;
  lastRtcPollMs = millis();
  return true;
}

// =============================================================================
// 7. DUAL-SERVO CONTROLLER (360° Compartment Servo + 180° Lid/Slot Gate Servo)
// =============================================================================
void initServos() {
  // Keep both servo signal pins LOW & detached at boot to avoid USB brownout spikes
  pinMode(PIN_SERVO_ROTATE, OUTPUT);
  digitalWrite(PIN_SERVO_ROTATE, LOW);
  pinMode(PIN_SERVO_GATE, OUTPUT);
  digitalWrite(PIN_SERVO_GATE, LOW);
  currentSlotIdx = 0;
  activeSlot = -1;
  servoState = SERVO_IDLE;
  Serial.println(F("[SERVO] Ready & detached (D5=360° Wheel, D7=180° Gate)."));
}

bool isDispenserBusy() {
  return servoState != SERVO_IDLE;
}

uint8_t currentSlotNumber() {
  if (activeSlot >= 0 && servoState == SERVO_ROTATING) {
    return static_cast<uint8_t>(activeSlot + 1);
  }
  return static_cast<uint8_t>((currentSlotIdx % NUM_SLOTS) + 1);
}

bool startDispenseSlot(uint8_t slotIdx) {
  if (slotIdx >= NUM_SLOTS || servoState != SERVO_IDLE) return false;

  activeSlot = static_cast<int8_t>(slotIdx);

  // Shortest-path slot delta in [-6, +6]
  int8_t diff = static_cast<int8_t>(slotIdx) - static_cast<int8_t>(currentSlotIdx);
  int8_t half = static_cast<int8_t>(NUM_SLOTS / 2);
  if (diff > half) diff -= static_cast<int8_t>(NUM_SLOTS);
  else if (diff < -half) diff += static_cast<int8_t>(NUM_SLOTS);

  uint8_t slotsToMove = static_cast<uint8_t>((diff >= 0) ? diff : -diff);
  rotationDurationMs = static_cast<unsigned long>(slotsToMove) * static_cast<unsigned long>(state.servoMsPerSlot);
  servoStateMs = millis();

  if (slotsToMove > 0) {
    int pulseUs = (diff > 0) ? SERVO_360_CW_US : SERVO_360_CCW_US;
    rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    rotorServo.writeMicroseconds(pulseUs);
    servoState = SERVO_ROTATING;
    Serial.print(F("[ROTOR-360] Moving "));
    Serial.print(slotsToMove);
    Serial.print(F(" slot(s) ("));
    Serial.print(rotationDurationMs);
    Serial.print(F(" ms) -> Slot "));
    Serial.println(slotIdx + 1);
  } else {
    servoState = SERVO_ROTOR_SETTLE;
    Serial.print(F("[ROTOR-360] Already aligned on Slot "));
    Serial.println(slotIdx + 1);
  }
  return true;
}

void updateServos() {
  if (servoState == SERVO_IDLE || servoState == SERVO_DONE) return;
  unsigned long nowMs = millis();

  switch (servoState) {
    case SERVO_ROTATING:
      if (nowMs - servoStateMs >= rotationDurationMs) {
        rotorServo.writeMicroseconds(SERVO_360_STOP_US);
        currentSlotIdx = static_cast<uint8_t>(activeSlot);
        servoState = SERVO_ROTOR_BRAKE;
        servoStateMs = nowMs;
      }
      break;

    case SERVO_ROTOR_BRAKE:
      if (nowMs - servoStateMs >= ROTOR_BRAKE_MS) {
        rotorServo.detach();
        digitalWrite(PIN_SERVO_ROTATE, LOW);
        servoState = SERVO_ROTOR_SETTLE;
        servoStateMs = nowMs;
      }
      break;

    case SERVO_ROTOR_SETTLE:
      if (nowMs - servoStateMs >= ROTOR_SETTLE_MS) {
        gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
        gateServo.write(GATE_OPEN_ANGLE);
        servoState = SERVO_GATE_OPEN;
        servoStateMs = nowMs;
        Serial.print(F("[GATE-180] Opened lid/slot gate for Slot "));
        Serial.println(activeSlot + 1);
      }
      break;

    case SERVO_GATE_OPEN:
      if (nowMs - servoStateMs >= GATE_OPEN_HOLD_MS) {
        gateServo.write(GATE_CLOSED_ANGLE);
        servoState = SERVO_GATE_CLOSING;
        servoStateMs = nowMs;
      }
      break;

    case SERVO_GATE_CLOSING:
      if (nowMs - servoStateMs >= GATE_CLOSE_SETTLE_MS) {
        gateServo.detach();
        digitalWrite(PIN_SERVO_GATE, LOW);
        servoState = SERVO_DONE;
        Serial.print(F("[GATE-180] Closed lid/slot gate for Slot "));
        Serial.println(activeSlot + 1);
      }
      break;

    default:
      break;
  }
}

void moveGateManual(bool openGate) {
  if (isDispenserBusy()) {
    Serial.println(F("[GATE-180] Busy — wait for active dispense cycle."));
    return;
  }
  gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  gateServo.write(openGate ? GATE_OPEN_ANGLE : GATE_CLOSED_ANGLE);
  delay(450);
  gateServo.detach();
  digitalWrite(PIN_SERVO_GATE, LOW);
  Serial.println(openGate ? F("[GATE-180] Manually OPENED.") : F("[GATE-180] Manually CLOSED."));
}

void jogRotorMs(int32_t signedMs) {
  if (isDispenserBusy() || signedMs == 0) return;
  int pulseUs = (signedMs > 0) ? SERVO_360_CW_US : SERVO_360_CCW_US;
  uint32_t dur = static_cast<uint32_t>((signedMs > 0) ? signedMs : -signedMs);
  if (dur > 3000U) dur = 3000U;

  rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  rotorServo.writeMicroseconds(pulseUs);
  unsigned long startMs = millis();
  while (millis() - startMs < dur) {
    yield();
    delay(5);
  }
  rotorServo.writeMicroseconds(SERVO_360_STOP_US);
  delay(ROTOR_BRAKE_MS);
  rotorServo.detach();
  digitalWrite(PIN_SERVO_ROTATE, LOW);

  Serial.print(F("[ROTOR-360] Jogged "));
  Serial.print(signedMs);
  Serial.println(F(" ms."));
}

// =============================================================================
// 8. SCHEDULER & OFFLINE ALARM QUEUE
// =============================================================================
const char* dispensingStatusString() {
  if (!rtcHealthy) return "rtc_error";
  if (isDispenserBusy() || jobCount > 0) return "dispensing";
  return "idle";
}

bool isAlarmTriggeredToday(uint8_t idx) {
  return (idx < MAX_ALARMS) && ((state.triggeredMask & (1U << idx)) != 0);
}

bool isSlotQueued(uint8_t slotIdx) {
  if (isDispenserBusy() && activeJob.slotIdx == slotIdx) return true;
  for (uint8_t i = 0; i < jobCount; ++i) {
    if (jobQueue[(jobHead + i) % MAX_SLOT_JOBS].slotIdx == slotIdx) return true;
  }
  return false;
}

void pushSlotJob(const SlotJob& j) {
  if (jobCount >= MAX_SLOT_JOBS) return;
  jobQueue[jobTail] = j;
  jobTail = (jobTail + 1U) % MAX_SLOT_JOBS;
  ++jobCount;
}

SlotJob popSlotJob() {
  SlotJob j = jobQueue[jobHead];
  jobHead = (jobHead + 1U) % MAX_SLOT_JOBS;
  --jobCount;
  return j;
}

void pushPendingEvent(const PendingHistoryEvent& ev) {
  if (eventCount >= MAX_PENDING_EVENTS) {
    eventHead = (eventHead + 1U) % MAX_PENDING_EVENTS;
    --eventCount;
  }
  eventQueue[eventTail] = ev;
  eventTail = (eventTail + 1U) % MAX_PENDING_EVENTS;
  ++eventCount;
}

bool enqueueMedicineDispense(uint8_t medIdx, uint8_t qty, const char* source) {
  if (medIdx >= NUM_MEDICINES || qty == 0) return false;
  uint8_t startSlot = medIdx * SLOTS_PER_MEDICINE;
  uint8_t queued = 0;

  for (uint8_t off = 0; off < SLOTS_PER_MEDICINE && queued < qty; ++off) {
    uint8_t slotIdx = startSlot + off;
    if ((state.slotFilledMask & (1U << slotIdx)) != 0 && !isSlotQueued(slotIdx)) {
      SlotJob j{};
      j.slotIdx = slotIdx;
      j.medIdx = medIdx;
      snprintf(j.source, sizeof(j.source), "%s", source ? source : "manual_app");
      pushSlotJob(j);
      ++queued;
    }
  }
  if (queued == 0) {
    Serial.print(F("[SCHED] Medicine "));
    Serial.print(medIdx + 1);
    Serial.println(F(" has 0 pills left!"));
    return false;
  }
  return true;
}

void handleSlotCompleted(uint8_t slotIdx) {
  uint8_t medIdx = (slotIdx < NUM_SLOTS) ? (slotIdx / SLOTS_PER_MEDICINE) : 0;
  if (slotIdx < NUM_SLOTS) {
    state.slotFilledMask &= static_cast<uint16_t>(~(1U << slotIdx));
    recomputeRemainingCounts();
    ++state.medicines[medIdx].givenQty;
    saveState();
  }

  PendingHistoryEvent ev{};
  ev.medicineId = medIdx + 1U;
  memcpy(ev.medicineName, state.medicines[medIdx].name, sizeof(ev.medicineName));
  ev.medicineName[sizeof(ev.medicineName) - 1] = '\0';
  ev.slotNumber = slotIdx + 1U;
  ev.scheduledQty = 1U;
  ev.dispensedQty = 1U;
  snprintf(ev.source, sizeof(ev.source), "%s", activeJob.source[0] ? activeJob.source : "rtc_alarm");
  snprintf(ev.status, sizeof(ev.status), "completed");
  if (rtcHealthy) {
    DateTime nowDt = currentRtcNow();
    snprintf(ev.dateStr, sizeof(ev.dateStr), "%04u-%02u-%02u", nowDt.year(), nowDt.month(), nowDt.day());
    ev.epochSec = rtcUnixTime;
  } else {
    snprintf(ev.dateStr, sizeof(ev.dateStr), "2026-12-05");
    ev.epochSec = 0;
  }

  pushPendingEvent(ev);
  forceCloudSync = true;
  Serial.print(F("[DROP] Slot "));
  Serial.print(slotIdx + 1);
  Serial.print(F(" ("));
  Serial.print(state.medicines[medIdx].name);
  Serial.println(F(") dispensed — queued for App telemetry."));
}

void updateScheduler() {
  // 1. Finish completed dispense cycle
  if (servoState == SERVO_DONE && activeSlot >= 0) {
    uint8_t finishedSlot = static_cast<uint8_t>(activeSlot);
    activeSlot = -1;
    servoState = SERVO_IDLE;
    handleSlotCompleted(finishedSlot);
  }

  // 2. Start next queued slot job
  if (!isDispenserBusy() && jobCount > 0) {
    activeJob = popSlotJob();
    if (startDispenseSlot(activeJob.slotIdx)) {
      forceCloudSync = true;
    }
  }

  if (!rtcHealthy) return;
  DateTime nowDt = currentRtcNow();

  // Midnight rollover
  if (state.year != nowDt.year() || state.month != nowDt.month() || state.day != nowDt.day()) {
    state.year = nowDt.year();
    state.month = nowDt.month();
    state.day = nowDt.day();
    state.triggeredMask = 0;
    saveState();
  }

  // 3. Evaluate RTC alarms offline (honoring YYYY-MM-DD skipDates)
  if (!isDispenserBusy() && jobCount == 0) {
    char todayBuf[16];
    snprintf(todayBuf, sizeof(todayBuf), "%04u-%02u-%02u", nowDt.year(), nowDt.month(), nowDt.day());
    uint16_t nowMin = static_cast<uint16_t>(nowDt.hour()) * 60U + nowDt.minute();

    for (uint8_t i = 0; i < state.alarmCount && i < MAX_ALARMS; ++i) {
      const AlarmEntry& a = state.alarms[i];
      if (!a.enabled || a.medicineId < 1 || a.medicineId > NUM_MEDICINES) continue;
      if (isAlarmTriggeredToday(i)) continue;

      uint16_t tgtMin = static_cast<uint16_t>(a.hour) * 60U + a.minute;
      if (nowMin >= tgtMin && nowMin < (tgtMin + DISPENSE_WINDOW_MINUTES)) {
        state.triggeredMask |= static_cast<uint16_t>(1U << i);
        saveState();

        bool skipped = false;
        for (uint8_t s = 0; s < a.skipCount && s < MAX_SKIP_DATES; ++s) {
          if (strncmp(a.skipDates[s], todayBuf, 10) == 0) {
            skipped = true;
            break;
          }
        }
        if (skipped) {
          Serial.print(F("[ALARM] Skipped by skipDate: "));
          Serial.println(todayBuf);
          continue;
        }
        enqueueMedicineDispense(static_cast<uint8_t>(a.medicineId - 1U), a.quantity, "rtc_alarm");
        break;
      }
    }
  }
}

// =============================================================================
// 9. REAL-TIME FIREBASE RTDB TELEMETRY (Zero-Fragmentation + Filtered Stream)
// =============================================================================
bool checkWifiConfigured() {
  return strlen(WIFI_STA_SSID) > 0 && strcmp(WIFI_STA_SSID, "YOUR_WIFI_SSID") != 0;
}

bool isFirebaseReady() {
  const char* key = activeApiKey();
  return strlen(FIREBASE_RTDB_URL) > 10 && strlen(DEVICE_ID) > 0 &&
         key && strlen(key) >= 6 && strcmp(key, "CHANGE_ME_USER_API_KEY") != 0;
}

bool buildApiKeyUrl(char* dst, size_t dstSize, const char* subPath) {
  int n = 0;
  if (strlen(FIREBASE_DB_AUTH) > 0) {
    n = snprintf(dst, dstSize, "%s/apiKeys/%s%s.json?auth=%s",
                 FIREBASE_RTDB_URL, activeApiKey(), subPath ? subPath : "", FIREBASE_DB_AUTH);
  } else {
    n = snprintf(dst, dstSize, "%s/apiKeys/%s%s.json",
                 FIREBASE_RTDB_URL, activeApiKey(), subPath ? subPath : "");
  }
  return n > 0 && static_cast<size_t>(n) < dstSize;
}

bool buildDispenserUrl(char* dst, size_t dstSize, const char* subPath) {
  char rel[96];
  int r = snprintf(rel, sizeof(rel), "/dispenser/%s%s", DEVICE_ID, subPath ? subPath : "");
  if (r <= 0 || static_cast<size_t>(r) >= sizeof(rel)) return false;
  return buildApiKeyUrl(dst, dstSize, rel);
}

bool hasEnoughHeapForTls() {
  if (ESP.getFreeHeap() < MIN_TLS_FREE_HEAP) {
    Serial.print(F("[NET] Low heap ("));
    Serial.print(ESP.getFreeHeap());
    Serial.println(F(" B) — deferring HTTPS sync."));
    return false;
  }
  return true;
}

void initWifiAndCloud() {
  WiFi.persistent(false); // Prevents flash wear & boot-time flash corruption
  wifiConfigured = checkWifiConfigured();

  if (wifiConfigured) {
    WiFi.mode(WIFI_STA);
    WiFi.setOutputPower(12.0f); // Match 12 dBm cap for USB/Li-ion stability
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASS);
    Serial.print(F("[WIFI] Connecting to "));
    Serial.println(WIFI_STA_SSID);
  } else {
    // Power down Wi-Fi radio while placeholder SSID is active (saves power & avoids USB spikes)
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
    Serial.println(F("[WIFI] Placeholder SSID — radio OFF (offline DS3231/Serial mode)."));
  }

  if (!isFirebaseReady()) {
    Serial.println(F("[APIKEY] Paste SMD-... key in code or type: APIKEY SMD-..."));
  }
}

bool verifyApiKeyActive() {
  if (!hasEnoughHeapForTls() || !buildApiKeyUrl(urlBuf, sizeof(urlBuf), "/status")) return false;

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 512);
  client.setTimeout(HTTPS_TIMEOUT_MS);

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(false);
  if (!https.begin(client, urlBuf)) return false;

  int code = https.GET();
  bool revoked = false;
  if (code == HTTP_CODE_OK) {
    String payload = https.getString();
    revoked = (payload.indexOf(F("revoked")) >= 0);
  }
  https.end();
  client.stop();
  yield();

  if (code != HTTP_CODE_OK) return true;
  if (revoked) {
    if (!apiKeyRevoked) {
      Serial.println(F("[APIKEY] Key revoked in App! Update via: APIKEY <new_key>"));
    }
    apiKeyRevoked = true;
    return false;
  }
  apiKeyRevoked = false;
  return true;
}

bool sendTelemetryHeartbeat() {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/status")) return false;

  char rtcBuf[32] = "RTC_ERR";
  if (rtcHealthy) {
    DateTime nowDt = currentRtcNow();
    snprintf(rtcBuf, sizeof(rtcBuf), "%04u-%02u-%02u %02u:%02u:%02u",
             nowDt.year(), nowDt.month(), nowDt.day(),
             nowDt.hour(), nowDt.minute(), nowDt.second());
  }

  snprintf(jsonBuf, sizeof(jsonBuf),
           "{\"online\":true,\"lastSeenMs\":{\".sv\":\"timestamp\"},"
           "\"rtcTime\":\"%s\",\"dispensingState\":\"%s\","
           "\"slotFilledMask\":%u,\"currentSlot\":%u,"
           "\"syncedAlarmCount\":%u,\"syncedRevision\":%lu,"
           "\"wifiRssi\":%d,\"pendingOfflineEvents\":%u}",
           rtcBuf, dispensingStatusString(),
           static_cast<unsigned>(state.slotFilledMask & 0x0FFFU),
           static_cast<unsigned>(currentSlotNumber()),
           static_cast<unsigned>(state.alarmCount),
           static_cast<unsigned long>(state.syncedRevision),
           static_cast<int>(WiFi.RSSI()),
           static_cast<unsigned>(eventCount));

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  client.setTimeout(HTTPS_TIMEOUT_MS);

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(false);
  if (!https.begin(client, urlBuf)) return false;
  https.addHeader(F("Content-Type"), F("application/json"));

  int code = https.PATCH(reinterpret_cast<uint8_t*>(jsonBuf), strlen(jsonBuf));
  https.end();
  client.stop();
  yield();
  return (code >= 200 && code < 300);
}

bool pushHistoryEvent(const PendingHistoryEvent& ev) {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/history")) return false;

  char escapedName[42];
  escapeJsonString(ev.medicineName, escapedName, sizeof(escapedName));

  snprintf(jsonBuf, sizeof(jsonBuf),
           "{\"medicineId\":%u,\"medicineName\":\"%s\",\"slotNumber\":%u,"
           "\"scheduledQty\":%u,\"dispensedQty\":%u,\"source\":\"%s\","
           "\"status\":\"%s\",\"dateStr\":\"%s\","
           "\"timestampMs\":{\".sv\":\"timestamp\"}}",
           static_cast<unsigned>(ev.medicineId), escapedName,
           static_cast<unsigned>(ev.slotNumber),
           static_cast<unsigned>(ev.scheduledQty),
           static_cast<unsigned>(ev.dispensedQty),
           ev.source, ev.status, ev.dateStr);

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  client.setTimeout(HTTPS_TIMEOUT_MS);

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(false);
  if (!https.begin(client, urlBuf)) return false;
  https.addHeader(F("Content-Type"), F("application/json"));

  int code = https.POST(reinterpret_cast<uint8_t*>(jsonBuf), strlen(jsonBuf));
  https.end();
  client.stop();
  yield();
  if (code < 200 || code >= 300) return false;

  uint8_t medIdx = (ev.medicineId >= 1 && ev.medicineId <= NUM_MEDICINES) ? (ev.medicineId - 1U) : 0;
  char medPath[24];
  snprintf(medPath, sizeof(medPath), "/medicines/med%u", static_cast<unsigned>(ev.medicineId));
  if (buildDispenserUrl(urlBuf, sizeof(urlBuf), medPath)) {
    snprintf(jsonBuf, sizeof(jsonBuf), "{\"remainingQty\":%u,\"givenQty\":%u}",
             static_cast<unsigned>(state.medicines[medIdx].remainingQty),
             static_cast<unsigned>(state.medicines[medIdx].givenQty));
    if (https.begin(client, urlBuf)) {
      https.addHeader(F("Content-Type"), F("application/json"));
      https.PATCH(reinterpret_cast<uint8_t*>(jsonBuf), strlen(jsonBuf));
      https.end();
      client.stop();
    }
  }
  yield();
  sendTelemetryHeartbeat();
  return true;
}

void markManualCommandStatus(const char* st) {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/manualCommand")) return;

  snprintf(jsonBuf, sizeof(jsonBuf), "{\"status\":\"%s\"}", st ? st : "failed");

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 512);
  client.setTimeout(HTTPS_TIMEOUT_MS);

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(false);
  if (https.begin(client, urlBuf)) {
    https.addHeader(F("Content-Type"), F("application/json"));
    https.PATCH(reinterpret_cast<uint8_t*>(jsonBuf), strlen(jsonBuf));
    https.end();
    client.stop();
  }
  yield();
}

void pullCloudConfig() {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "")) return;

  // Stream + Filter: skips unbounded /history node on the fly so ESP8266 never runs out of RAM
  JsonDocument filter;
  filter["rtcSyncEpoch"] = true;
  filter["alarmsRevision"] = true;
  filter["medicines"] = true;
  filter["status"]["slotFilledMask"] = true;
  filter["alarms"] = true;
  filter["manualCommand"] = true;

  JsonDocument doc;
  {
    BearSSL::WiFiClientSecure client;
    client.setInsecure();
    client.setBufferSizes(4096, 512);
    client.setTimeout(HTTPS_TIMEOUT_MS);

    HTTPClient https;
    https.useHTTP10(true); // Required for clean streaming without HTTP chunk headers
    https.setTimeout(HTTPS_TIMEOUT_MS);
    https.setReuse(false);
    if (!https.begin(client, urlBuf)) return;

    int code = https.GET();
    if (code != HTTP_CODE_OK) {
      https.end();
      client.stop();
      return;
    }

    DeserializationError err = deserializeJson(doc, https.getStream(), DeserializationOption::Filter(filter));
    https.end();
    client.stop();
    yield();
    if (err || doc.isNull()) return;
  }

  // Auto-sync DS3231 RTC if phone timestamp differs by > 90s
  uint32_t syncEpoch = doc["rtcSyncEpoch"] | 0UL;
  if (syncEpoch > 1700000000UL && rtcHealthy) {
    uint32_t localEpoch = rtcUnixTime;
    uint32_t diff = (syncEpoch > localEpoch) ? (syncEpoch - localEpoch) : (localEpoch - syncEpoch);
    if (diff > 90UL) {
      setRtcDateTime(DateTime(syncEpoch));
      Serial.println(F("[RTC] Auto-synced clock from MediKit App."));
    }
  }

  bool changed = false;
  if (eventCount == 0 && jobCount == 0 && !isDispenserBusy()) {
    for (uint8_t i = 0; i < NUM_MEDICINES; ++i) {
      char key[8];
      snprintf(key, sizeof(key), "med%u", static_cast<unsigned>(i + 1U));
      JsonObject mo = doc["medicines"][key];
      if (!mo.isNull()) {
        const char* nm = mo["name"] | state.medicines[i].name;
        uint16_t gq = mo["givenQty"] | state.medicines[i].givenQty;
        if (strncmp(state.medicines[i].name, nm, sizeof(MedicineData::name)) != 0 ||
            gq > state.medicines[i].givenQty) {
          snprintf(state.medicines[i].name, sizeof(MedicineData::name), "%s", nm);
          if (gq > state.medicines[i].givenQty) state.medicines[i].givenQty = gq;
          changed = true;
        }
      }
    }
    if (!doc["status"]["slotFilledMask"].isNull()) {
      uint16_t cloudMask = (doc["status"]["slotFilledMask"] | state.slotFilledMask) & 0x0FFFU;
      if (state.slotFilledMask != cloudMask) {
        state.slotFilledMask = cloudMask;
        recomputeRemainingCounts();
        changed = true;
      }
    }
  }

  uint32_t cloudRev = doc["alarmsRevision"] | 0UL;
  bool hasAlarmsObj = doc["alarms"].is<JsonObject>();
  if (hasAlarmsObj || cloudRev > 0UL) {
    memset(parsedAlarmsScratch, 0, sizeof(parsedAlarmsScratch));
    AlarmEntry* parsed = parsedAlarmsScratch;
    uint8_t cnt = 0;

    if (hasAlarmsObj) {
      for (JsonPair kv : doc["alarms"].as<JsonObject>()) {
        JsonObject ao = kv.value().as<JsonObject>();
        if (ao.isNull()) continue;
        uint8_t medId = ao["medicineId"] | 0;
        if (medId < 1 || medId > NUM_MEDICINES) continue;
        uint8_t qty = ao["quantity"] | 1;
        if (qty < 1) qty = 1;
        if (qty > SLOTS_PER_MEDICINE) qty = SLOTS_PER_MEDICINE;
        uint8_t en = (ao["enabled"] | true) ? 1 : 0;

        for (JsonVariant tv : ao["times"].as<JsonArray>()) {
          if (cnt >= MAX_ALARMS) break;
          const char* ts = tv.as<const char*>();
          unsigned int hh = 0, mm = 0;
          if (!ts || sscanf(ts, "%u:%u", &hh, &mm) != 2 || hh >= 24U || mm >= 60U) continue;
          AlarmEntry& dst = parsed[cnt++];
          snprintf(dst.alarmKey, sizeof(dst.alarmKey), "%.16s_%02u%02u", kv.key().c_str(), hh, mm);
          dst.medicineId = medId;
          dst.hour = static_cast<uint8_t>(hh);
          dst.minute = static_cast<uint8_t>(mm);
          dst.quantity = qty;
          dst.enabled = en;
          dst.skipCount = 0;
          for (JsonVariant sv : ao["skipDates"].as<JsonArray>()) {
            if (dst.skipCount >= MAX_SKIP_DATES) break;
            const char* ds = sv.as<const char*>();
            if (ds && strlen(ds) == 10U) {
              snprintf(dst.skipDates[dst.skipCount++], 11U, "%s", ds);
            }
          }
        }
      }
    }

    uint16_t newTrig = 0;
    for (uint8_t i = 0; i < cnt; ++i) {
      for (uint8_t o = 0; o < state.alarmCount; ++o) {
        if (strcmp(state.alarms[o].alarmKey, parsed[i].alarmKey) == 0 && isAlarmTriggeredToday(o)) {
          newTrig |= static_cast<uint16_t>(1U << i);
          break;
        }
      }
    }

    bool differ = (state.alarmCount != cnt || state.triggeredMask != newTrig);
    for (uint8_t i = 0; !differ && i < cnt; ++i) {
      if (memcmp(&state.alarms[i], &parsed[i], sizeof(AlarmEntry)) != 0) differ = true;
    }
    if (differ) {
      state.alarmCount = cnt;
      state.triggeredMask = newTrig;
      for (uint8_t i = 0; i < cnt; ++i) state.alarms[i] = parsed[i];
      changed = true;
    }
    if (cloudRev > 0UL && state.syncedRevision != cloudRev) {
      state.syncedRevision = cloudRev;
      changed = true;
    }
  }

  if (changed) {
    saveState();
    Serial.print(F("[SYNC] Saved EEPROM alarms="));
    Serial.print(state.alarmCount);
    Serial.print(F(", rev="));
    Serial.println(state.syncedRevision);
  }

  // Remote manualCommand ("Drop 1 Pill" button in MediKit App)
  JsonObject cmd = doc["manualCommand"].as<JsonObject>();
  if (!cmd.isNull()) {
    const char* st = cmd["status"] | "";
    const char* reqId = cmd["requestId"] | "";
    uint8_t medId = cmd["medicineId"] | 0;
    uint8_t qty = cmd["quantity"] | 1;
    if (strcmp(st, "pending") == 0 && strlen(reqId) > 0 &&
        strcmp(reqId, lastManualCmdId) != 0 && medId >= 1 && medId <= NUM_MEDICINES) {
      snprintf(lastManualCmdId, sizeof(lastManualCmdId), "%s", reqId);
      bool ok = enqueueMedicineDispense(static_cast<uint8_t>(medId - 1U), qty, "manual_app");
      markManualCommandStatus(ok ? "completed" : "failed");
    }
  }
}

void updateCloudTelemetry() {
  if (!wifiConfigured) return;

  bool connected = (WiFi.status() == WL_CONNECTED);
  if (connected && !wifiWasConnected) {
    wifiWasConnected = true;
    forceCloudSync = true;
    Serial.print(F("[WIFI] Connected! IP: "));
    Serial.println(WiFi.localIP());
  } else if (!connected && wifiWasConnected) {
    wifiWasConnected = false;
    Serial.println(F("[WIFI] Offline — DS3231 RTC & EEPROM alarms remain active."));
  }

  if (!connected || !isFirebaseReady() || isDispenserBusy()) return;

  unsigned long nowMs = millis();

  // 1. Flush drop history events immediately so App updates in real time
  if (!apiKeyRevoked && eventCount > 0) {
    if (nowMs - lastHistoryPushMs >= HISTORY_RETRY_INTERVAL_MS) {
      lastHistoryPushMs = nowMs;
      if (pushHistoryEvent(eventQueue[eventHead])) {
        eventHead = (eventHead + 1U) % MAX_PENDING_EVENTS;
        --eventCount;
      }
    }
    return;
  }

  // 2. Periodic 5s sync + live telemetry heartbeat
  if (forceCloudSync || (nowMs - lastCloudSyncMs >= FIREBASE_SYNC_INTERVAL_MS)) {
    forceCloudSync = false;
    lastCloudSyncMs = nowMs;
    if (!verifyApiKeyActive()) return;
    pullCloudConfig();
    sendTelemetryHeartbeat();
  }
}

// =============================================================================
// 10. SERIAL MONITOR CLI & HEARTBEAT (115200 baud)
// =============================================================================
void printHelp() {
  Serial.println(F("\n--- MediKit Dual-Servo (360° + 180°) Serial CLI ---"));
  Serial.println(F("  HELP                        Show commands"));
  Serial.println(F("  STATUS                      Show RTC, Wi-Fi, servos, slots & heap"));
  Serial.println(F("  QUIET                       Toggle 10s Serial alive heartbeat"));
  Serial.println(F("  APIKEY <SMD-...>            Save permanent API key in EEPROM"));
  Serial.println(F("  DROP <1..3> [1..4]          Dispense Medicine 1..3"));
  Serial.println(F("  SLOT <1..12>                Move 360° servo to Slot & cycle 180° gate"));
  Serial.println(F("  GATE OPEN | GATE CLOSE      Manually test 180° lid/slot servo"));
  Serial.println(F("  LOAD <1..3> <0..4>          Set loaded slot count for Medicine 1..3"));
  Serial.println(F("  JOG <+/-ms>                 Jog 360° servo (+/-ms) to align Slot 1"));
  Serial.println(F("  TUNE <30..2000>             Save 360° servo ms-per-slot in EEPROM"));
  Serial.println(F("  HOME                        Set current wheel position as Slot 1"));
  Serial.println(F("  SYNC                        Push real-time telemetry to App now"));
  Serial.println(F("  RESET                       Clear today's alarm trigger flags"));
  Serial.println(F("  FACTORY                     Restore default 12-slot EEPROM settings"));
  Serial.println(F("  SET YYYY-MM-DD HH:MM:SS     Set DS3231 RTC date & time"));
  Serial.println(F("---------------------------------------------------\n"));
}

void printStatus() {
  Serial.println(F("\n=== MediKit Smart Dispenser Status ==="));
  Serial.println(F("Hardware  : NodeMCU ESP8266 + 360° Wheel (D5) + 180° Gate (D7) + DS3231"));
  Serial.print(F("Free Heap : "));
  Serial.print(ESP.getFreeHeap());
  Serial.println(F(" bytes"));

  Serial.print(F("RTC       : "));
  if (rtcHealthy) {
    DateTime nowDt = currentRtcNow();
    char buf[32];
    snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
             nowDt.year(), nowDt.month(), nowDt.day(),
             nowDt.hour(), nowDt.minute(), nowDt.second());
    Serial.println(buf);
  } else {
    Serial.println(F("NOT FOUND (check D2=SDA, D1=SCL, 3V3, GND)"));
  }

  Serial.print(F("Wi-Fi     : "));
  if (!wifiConfigured) Serial.println(F("Disabled (set WIFI_STA_SSID in code)"));
  else if (WiFi.status() == WL_CONNECTED) Serial.println(WiFi.localIP());
  else Serial.println(F("Connecting... (offline RTC active)"));

  Serial.print(F("API Key   : "));
  Serial.println(activeApiKey());
  Serial.print(F("Slot/Tune : Slot "));
  Serial.print(currentSlotNumber());
  Serial.print(F("/12  ("));
  Serial.print(state.servoMsPerSlot);
  Serial.println(F(" ms/slot)"));
  Serial.print(F("Mask/Alms : 0x"));
  Serial.print(state.slotFilledMask & 0x0FFFU, HEX);
  Serial.print(F("  |  Alarms="));
  Serial.println(state.alarmCount);

  for (uint8_t i = 0; i < NUM_MEDICINES; ++i) {
    char ln[80];
    snprintf(ln, sizeof(ln), "  [M%u S%02u-%02u] %-16s Left=%u/4  Given=%u",
             static_cast<unsigned>(i + 1U),
             static_cast<unsigned>(i * 4U + 1U),
             static_cast<unsigned>(i * 4U + 4U),
             state.medicines[i].name,
             static_cast<unsigned>(state.medicines[i].remainingQty),
             static_cast<unsigned>(state.medicines[i].givenQty));
    Serial.println(ln);
  }
  Serial.println(F("======================================\n"));
}

void updateSerialHeartbeat() {
  if (!serialHeartbeatEnabled || isDispenserBusy()) return;
  unsigned long nowMs = millis();
  if (nowMs - lastHeartbeatLogMs < HEARTBEAT_LOG_INTERVAL_MS) return;
  lastHeartbeatLogMs = nowMs;

  char rtcBuf[20] = "NO_RTC";
  if (rtcHealthy) {
    DateTime nowDt = currentRtcNow();
    snprintf(rtcBuf, sizeof(rtcBuf), "%02u:%02u:%02u", nowDt.hour(), nowDt.minute(), nowDt.second());
  }

  Serial.print(F("[ALIVE] up="));
  Serial.print(nowMs / 1000UL);
  Serial.print(F("s | RTC="));
  Serial.print(rtcBuf);
  Serial.print(F(" | WiFi="));
  if (!wifiConfigured) Serial.print(F("OFF"));
  else if (WiFi.status() == WL_CONNECTED) Serial.print(WiFi.localIP());
  else Serial.print(F("WAIT"));
  Serial.print(F(" | Slot="));
  Serial.print(currentSlotNumber());
  Serial.print(F("/12 | Heap="));
  Serial.print(ESP.getFreeHeap() / 1024UL);
  Serial.println(F("KB (type HELP or QUIET)"));
}

void processSerialCommand(char* cmd) {
  while (*cmd == ' ' || *cmd == '\t') ++cmd;
  size_t len = strlen(cmd);
  while (len > 0 && (cmd[len - 1] == ' ' || cmd[len - 1] == '\t' ||
                     cmd[len - 1] == '\r' || cmd[len - 1] == '\n')) {
    cmd[--len] = '\0';
  }
  if (len == 0) return;

  if (strcasecmp(cmd, "HELP") == 0) {
    printHelp();
  } else if (strcasecmp(cmd, "STATUS") == 0) {
    printStatus();
  } else if (strcasecmp(cmd, "QUIET") == 0) {
    serialHeartbeatEnabled = !serialHeartbeatEnabled;
    Serial.println(serialHeartbeatEnabled ? F("[CMD] 10s heartbeat ON.") : F("[CMD] 10s heartbeat OFF."));
  } else if (strcasecmp(cmd, "HOME") == 0) {
    currentSlotIdx = 0;
    forceCloudSync = true;
    Serial.println(F("[ROTOR-360] Calibrated current position as Slot 1."));
  } else if (strcasecmp(cmd, "SYNC") == 0) {
    forceCloudSync = true;
    apiKeyRevoked = false;
    Serial.println(F("[CMD] Real-time sync queued."));
  } else if (strcasecmp(cmd, "RESET") == 0) {
    state.triggeredMask = 0;
    saveState();
    Serial.println(F("[EEPROM] Cleared today's trigger flags."));
  } else if (strcasecmp(cmd, "FACTORY") == 0) {
    initDefaultState();
    Serial.println(F("[EEPROM] Restored default 12-slot settings."));
    printStatus();
  } else if (strcasecmp(cmd, "GATE OPEN") == 0) {
    moveGateManual(true);
  } else if (strcasecmp(cmd, "GATE CLOSE") == 0) {
    moveGateManual(false);
  } else if (strncasecmp(cmd, "APIKEY", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t')) {
    const char* k = cmd + 7;
    while (*k == ' ' || *k == '\t') ++k;
    if (strlen(k) >= 6U && strlen(k) < sizeof(state.apiKey)) {
      snprintf(state.apiKey, sizeof(state.apiKey), "%s", k);
      saveState();
      apiKeyRevoked = false;
      forceCloudSync = true;
      Serial.print(F("[EEPROM] API key saved: "));
      Serial.println(state.apiKey);
    } else {
      Serial.println(F("[CMD] Usage: APIKEY SMD-XXXXXXXXXXXXXXXXXXXX"));
    }
  } else if (strncasecmp(cmd, "DROP", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int med = 0, qty = 1;
    if (sscanf(cmd + 5, "%d %d", &med, &qty) >= 1 &&
        med >= 1 && med <= NUM_MEDICINES && qty >= 1 && qty <= SLOTS_PER_MEDICINE) {
      enqueueMedicineDispense(static_cast<uint8_t>(med - 1), static_cast<uint8_t>(qty), "manual_app");
    } else {
      Serial.println(F("[CMD] Usage: DROP <1..3> [1..4]"));
    }
  } else if (strncasecmp(cmd, "SLOT", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int s = atoi(cmd + 5);
    if (s >= 1 && s <= NUM_SLOTS) {
      SlotJob j{static_cast<uint8_t>(s - 1), static_cast<uint8_t>((s - 1) / SLOTS_PER_MEDICINE), "manual_app"};
      pushSlotJob(j);
    } else {
      Serial.println(F("[CMD] Usage: SLOT <1..12>"));
    }
  } else if (strncasecmp(cmd, "LOAD", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int med = 0, qty = -1;
    if (sscanf(cmd + 5, "%d %d", &med, &qty) == 2 &&
        med >= 1 && med <= NUM_MEDICINES && qty >= 0 && qty <= SLOTS_PER_MEDICINE) {
      uint8_t start = static_cast<uint8_t>((med - 1) * SLOTS_PER_MEDICINE);
      for (uint8_t i = 0; i < SLOTS_PER_MEDICINE; ++i) {
        uint16_t b = static_cast<uint16_t>(1U << (start + i));
        if (i < qty) state.slotFilledMask |= b;
        else state.slotFilledMask &= static_cast<uint16_t>(~b);
      }
      recomputeRemainingCounts();
      saveState();
      forceCloudSync = true;
      printStatus();
    } else {
      Serial.println(F("[CMD] Usage: LOAD <1..3> <0..4>"));
    }
  } else if (strncasecmp(cmd, "JOG", 3) == 0 && (cmd[3] == ' ' || cmd[3] == '\t')) {
    jogRotorMs(static_cast<int32_t>(atol(cmd + 4)));
  } else if (strncasecmp(cmd, "TUNE", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int ms = atoi(cmd + 5);
    if (ms >= 30 && ms <= 2000) {
      state.servoMsPerSlot = static_cast<uint16_t>(ms);
      saveState();
      Serial.print(F("[EEPROM] Saved 360° tune = "));
      Serial.print(ms);
      Serial.println(F(" ms/slot"));
    } else {
      Serial.println(F("[CMD] Usage: TUNE <30..2000>"));
    }
  } else if (strncasecmp(cmd, "SET", 3) == 0 && (cmd[3] == ' ' || cmd[3] == '\t')) {
    unsigned int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (sscanf(cmd + 4, "%u-%u-%u %u:%u:%u", &y, &m, &d, &hh, &mm, &ss) == 6 &&
        setRtcDateTime(DateTime(y, m, d, hh, mm, ss))) {
      forceCloudSync = true;
      Serial.println(F("[CMD] DS3231 RTC updated."));
    } else {
      Serial.println(F("[CMD] Usage: SET YYYY-MM-DD HH:MM:SS"));
    }
  } else {
    Serial.println(F("[CMD] Unknown command. Type HELP."));
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (serialLen > 0) {
        serialLine[serialLen] = '\0';
        processSerialCommand(serialLine);
        serialLen = 0;
      }
    } else if (serialLen < sizeof(serialLine) - 1U) {
      serialLine[serialLen++] = c;
    }
  }
}

// =============================================================================
// 11. ESP8266 RF PRE-INIT, SETUP & LOOP
// =============================================================================
// Runs inside SDK before chip_v6_rf_init() / tx_cap_init() to prevent 3.3V
// RF calibration brownout crashes on USB or Li-ion power.
RF_PRE_INIT() {
  system_phy_set_powerup_option(0); // Minimal boot RF init (skips 400 mA TX cal surge)
  system_phy_set_max_tpw(48);       // Cap max RF TX power to 12 dBm (USB & Li-ion safe)
}

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.setDebugOutput(false);
  delay(100);
  Serial.println();
  Serial.println(F("[BOOT] MediKit ESP8266 starting..."));
  Serial.flush();

  blinkStartupLed(); // 3 quick flashes on GPIO 2 (ESP-12E blue LED, never touches TX!)

  // Brief settle so Serial Monitor catches full banner after upload/reset
  for (uint8_t i = 0; i < 6; ++i) {
    delay(100);
    yield();
  }

  Serial.println();
  Serial.println(F("================================================="));
  Serial.println(F("MediKit Smart Medicine Dispenser (Optimized v2.0)"));
  Serial.print(F("Reset Reason : "));
  Serial.println(ESP.getResetReason());
  Serial.print(F("Free Heap    : "));
  Serial.print(ESP.getFreeHeap());
  Serial.println(F(" bytes"));
  Serial.println(F("================================================="));
  Serial.flush();

  Serial.println(F("[BOOT] 1/4 Initializing DS3231 RTC..."));
  Serial.flush();
  initRtc();
  yield();

  Serial.println(F("[BOOT] 2/4 Initializing Dual Servos..."));
  Serial.flush();
  initServos();
  yield();

  Serial.println(F("[BOOT] 3/4 Loading EEPROM State..."));
  Serial.flush();
  loadState();
  yield();

  Serial.println(F("[BOOT] 4/4 Configuring Wi-Fi & Telemetry..."));
  Serial.flush();
  initWifiAndCloud();
  yield();

  printHelp();
  printStatus();
  Serial.flush();
  lastHeartbeatLogMs = millis();
}

void loop() {
  updateStatusLed();
  pollSerial();
  updateRtc();
  updateServos();
  updateScheduler();
  updateCloudTelemetry();
  updateSerialHeartbeat();
  yield();
}
