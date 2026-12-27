/*
 * =============================================================================
 * MediKit — Smart Medicine Reminder & Automatic Dispenser (v3.0 · 8-Slot)
 * =============================================================================
 * Hardware:
 *   - NodeMCU ESP8266 (ESP-12E / CP2102)
 *   - Servo 1 (360° Continuous Rotation) -> D5 (GPIO 14) : 8-Slot Wheel (45°/slot)
 *   - Servo 2 (180° Positional)          -> D7 (GPIO 13) : Lid / Slot Gate
 *   - DS3231 I2C Real-Time Clock (0x68)  -> D2 (SDA), D1 (SCL), 3V3, GND
 *   - Power                              -> 3.7V 18650 + TP4056 + 5V Boost
 *   - Real-Time Display                  -> MediKit Android App via Firebase RTDB
 *
 * 8-Slot Customizable Mechanism:
 *   - Each compartment (Slot 1..8) independently stores its custom medicine name,
 *     dosage, loaded/empty state, and dispensed count in EEPROM.
 *   - Alarms target a specific Slot (1..8) and fire offline from DS3231 RTC.
 *     If the primary slot is empty, firmware checks other filled slots holding
 *     the exact same medicine name (case-insensitive) before reporting empty.
 *   - Instant "Drop Pill" commands from the app rotate directly to that slot
 *     and cycle the 180° gate, pushing history & telemetry back immediately.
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
#include <math.h>
#include <Wire.h>
#include <Servo.h>
#include <EEPROM.h>
#include <RTClib.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <ArduinoJson.h>
#include <stddef.h>
extern "C" {
#include "user_interface.h"
}

// =============================================================================
// 1. USER CONFIGURATION (Loaded from gitignored secrets.h — see secrets.example.h)
// =============================================================================
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// =============================================================================
// 2. HARDWARE PINS & 8-SLOT CONSTANTS (Explicit ESP8266 GPIOs)
// =============================================================================
constexpr uint8_t PIN_I2C_SDA      = 4;  // NodeMCU D2 (GPIO 4)  -> DS3231 RTC SDA
constexpr uint8_t PIN_I2C_SCL      = 5;  // NodeMCU D1 (GPIO 5)  -> DS3231 RTC SCL
constexpr uint8_t PIN_SERVO_ROTATE    = 14; // NodeMCU D5 (GPIO 14) -> 360° Wheel Servo
constexpr uint8_t PIN_SERVO_GATE      = 13; // NodeMCU D7 (GPIO 13) -> 180° Lid/Slot Servo
// [FUTURE IR SENSOR] Set to 1 when TCRT5000/FC-51 IR marker sensor is wired to D6 (GPIO 12)
#define ENABLE_IR_SLOT_SENSOR 0

#if ENABLE_IR_SLOT_SENSOR
constexpr uint8_t PIN_IR_SLOT_SENSOR  = 12; // NodeMCU D6 (GPIO 12) -> TCRT5000 IR Slot Marker Sensor
#endif
constexpr uint8_t PIN_STATUS_LED      = 2;  // NodeMCU D4 (GPIO 2)  -> ESP-12E Blue LED (Active LOW)

constexpr uint8_t NUM_SLOTS          = 8;  // 8 customizable physical slots (45° each)
constexpr uint8_t MAX_ALARMS         = 16;
constexpr uint8_t MAX_SKIP_DATES     = 4;
constexpr uint8_t MAX_SLOT_JOBS      = 8;
constexpr uint8_t MAX_PENDING_EVENTS = 12;

// Servo Calibration (360° Wheel Servo + 180° Gate Servo)
constexpr int SERVO_MIN_PULSE_US             = 500;
constexpr int SERVO_MAX_PULSE_US             = 2400;
constexpr uint16_t DEFAULT_360_STOP_US       = 1500U; // Neutral stop for 360° servo (tune via STOPUS)
// These are the calibrated values from the previously working firmware.
// 1360/1640 was too close to neutral and made the loaded wheel servo hum
// without enough starting torque.
constexpr uint16_t DEFAULT_360_CW_US         = 1100U; // Reliable CW torque under load
constexpr uint16_t DEFAULT_360_CCW_US        = 1900U; // Reliable CCW torque under load
constexpr uint16_t DEFAULT_360_STARTUP_MS    = 70U;   // Fixed static-friction spin-up lag per move (STARTUP)
constexpr uint16_t DEFAULT_360_MS_PER_SLOT   = 250U;  // Calibrated steady-state ms per 45° slot
constexpr uint16_t MIN_SAFE_MS_PER_SLOT      = 165U;
constexpr unsigned long ROTOR_BRAKE_MS       = 90UL;  // Hold neutral stop before detaching
constexpr unsigned long ROTOR_SETTLE_MS      = 160UL; // Mechanical settle before opening gate
constexpr unsigned long MAX_SINGLE_MOVE_MS   = 4500UL;// Hard watchdog: never spin endlessly
constexpr unsigned long IR_DEBOUNCE_MS       = 70UL;  // Minimum ms between compartment markers

constexpr uint8_t DEFAULT_GATE_CLOSED_ANGLE  = 90;    // 180° gate CLOSED (90° center)
constexpr uint8_t DEFAULT_GATE_OPEN_ANGLE    = 0;     // 180° gate OPEN (90° -> 0° swings opposite/right side)
constexpr unsigned long GATE_OPEN_HOLD_MS    = 950UL;
constexpr unsigned long GATE_SHAKE_AT_MS     = 380UL; // Mid-open anti-jam wiggle to free stuck pills
constexpr unsigned long GATE_CLOSE_SETTLE_MS = 450UL;

// Timing, Memory & Cloud Constants
constexpr uint8_t DS3231_I2C_ADDR                  = 0x68;
constexpr unsigned long SERIAL_BAUD_RATE           = 115200UL;
constexpr unsigned long RTC_POLL_INTERVAL_MS       = 1000UL;
constexpr unsigned long HEARTBEAT_LOG_INTERVAL_MS  = 10000UL;
constexpr unsigned long FIREBASE_SYNC_INTERVAL_MS   = 500UL;
constexpr unsigned long REV_CHECK_INTERVAL_MS       = 5000UL;
constexpr unsigned long CLOUD_HEARTBEAT_INTERVAL_MS = 10000UL;
constexpr unsigned long TIME_SYNC_INTERVAL_MS       = 60000UL;
constexpr unsigned long AUTO_PAIR_INTERVAL_MS       = 5000UL;
constexpr unsigned long APIKEY_VERIFY_INTERVAL_MS   = 60000UL;
constexpr unsigned long CLOUD_ERR_LOG_INTERVAL_MS   = 15000UL;
constexpr unsigned long HISTORY_RETRY_INTERVAL_MS   = 1000UL;
constexpr uint16_t DISPENSE_WINDOW_MINUTES          = 2U;
constexpr uint16_t HTTPS_TIMEOUT_MS                 = 2200U;
constexpr uint32_t MIN_TLS_FREE_HEAP               = 16000UL;
constexpr int32_t DEFAULT_TZ_OFFSET_SEC            = 19800; // IST (UTC+05:30) fallback until app sync
constexpr size_t EEPROM_SIZE                       = 2048U;
constexpr uint16_t EEPROM_MAGIC_V1                 = 0x4D66U; // 'Mf' — legacy v3.14 layout
constexpr uint16_t EEPROM_MAGIC                    = 0x4D67U; // 'Mg' — v3.15 position-aware FSM
constexpr uint8_t EEPROM_STORAGE_VERSION           = 2U;

// =============================================================================
// 3. DATA STRUCTURES & GLOBAL STATE (Static Buffers, Zero Heap Fragmentation)
// =============================================================================
struct SlotData {
  char name[20];      // Custom medicine name ("" if unassigned)
  char dosage[12];    // Optional dosage string (e.g., "500mg")
  uint8_t filled;     // 0 = empty/dispensed, 1 = loaded
  uint16_t givenQty;  // Total pills dispensed from this slot
};

struct AlarmEntry {
  char alarmKey[24];
  uint8_t slotNumber;   // Primary target compartment (1..8)
  uint8_t hour;         // 0..23 (local wall-clock time)
  uint8_t minute;       // 0..59 (local wall-clock time)
  uint8_t quantity;     // 1..8
  uint8_t enabled;      // 0 or 1
  uint8_t skipCount;    // 0..MAX_SKIP_DATES
  char skipDates[MAX_SKIP_DATES][11]; // "YYYY-MM-DD"
};

enum PositionConfidence : uint8_t {
  POSITION_UNKNOWN = 0,
  POSITION_ESTIMATED = 1,
  POSITION_MANUALLY_CONFIRMED = 2
};

struct RotorCalibration {
  uint16_t neutralPulseUs;
  uint16_t clockwisePulseUs;
  uint16_t anticlockwisePulseUs;
  float clockwiseMsPer45;
  float anticlockwiseMsPer45;
  uint16_t clockwiseStartupMs;
  uint16_t anticlockwiseStartupMs;
  uint16_t stopSettleMs;
};

struct WheelPosition {
  uint8_t previousSlot;              // 1..8
  uint8_t currentSlot;               // 1..8 (last completed estimated slot)
  uint8_t targetSlot;                // 1..8 (0 = none)
  float currentAngle;                // 0..359.99°
  float targetAngle;                 // 0..359.99°
  float movementStartAngle;          // 0..359.99°
  float signedMovementAngle;         // -180..+180°
  uint32_t movementStartedAt;
  uint32_t plannedMovementDuration;
  bool movementInProgress;
  PositionConfidence confidence;
};

struct PersistedStateV1 {
  uint16_t magic;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t slotFilledMask;
  uint16_t triggeredMask;
  uint16_t servoMsPerSlot;
  uint16_t servoCwMsPerSlot;
  uint16_t servoCcwMsPerSlot;
  uint16_t servoStopUs;
  uint16_t servoCwUs;
  uint16_t servoCcwUs;
  uint16_t rotorStartupMs;
  uint8_t gateClosedAngle;
  uint8_t gateOpenAngle;
  uint8_t lastSlotIdx;
  uint8_t moveInProgress;
  uint8_t positionConfidence;
  uint8_t rotorInvertDir;
  uint8_t irEnabled;
  uint8_t irActiveLow;
  uint16_t slotCenterDeg[NUM_SLOTS];
  uint8_t alarmCount;
  uint32_t syncedRevision;
  uint32_t syncedSlotsRevision;
  int32_t tzOffsetSec;
  char apiKey[32];
  char lastCmdReqId[32];
  SlotData slots[NUM_SLOTS];
  AlarmEntry alarms[MAX_ALARMS];
  uint8_t checksum;
};

struct PersistedState {
  uint16_t magic;
  uint8_t storageVersion;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t slotFilledMask;       // 8 bits: bit 0 = Slot 1 ... bit 7 = Slot 8
  uint16_t triggeredMask;       // 16 bits for daily alarm deduplication
  uint16_t servoMsPerSlot;      // Legacy/shared ms per 45° slot
  uint16_t servoCwMsPerSlot;    // Calibrated CW ms per 45° slot
  uint16_t servoCcwMsPerSlot;   // Calibrated CCW ms per 45° slot
  uint16_t servoStopUs;         // Neutral stop pulse (1400..1600 us)
  uint16_t servoCwUs;           // CW speed pulse (1000..1480 us)
  uint16_t servoCcwUs;          // CCW speed pulse (1520..2000 us)
  uint16_t rotorStartupMs;      // Fixed spin-up deadband added once per non-zero move (0..150 ms)
  uint8_t gateClosedAngle;      // 180° gate closed angle (0..180)
  uint8_t gateOpenAngle;        // 180° gate open angle (0..180)
  uint8_t lastSlotIdx;          // Last completed compartment index (0..7)
  uint8_t previousSlotIdx;      // Previous completed compartment index (0..7)
  uint8_t activeTargetSlotIdx;  // Target slot index during active operation (0..7)
  uint8_t moveInProgress;       // 1 while 360° wheel is rotating
  uint8_t gateInProgress;       // 1 while 180° gate cycle is active
  uint8_t positionConfidence;   // 0 = UNKNOWN, 1 = ESTIMATED, 2 = MANUALLY_CONFIRMED
  uint8_t rotorInvertDir;       // 0 = normal CW/CCW, 1 = inverted
  uint8_t irEnabled;            // 1 = count D6 IR compartment markers, 0 = timed fallback
  uint8_t irActiveLow;          // 1 = marker triggers LOW (typical TCRT5000), 0 = HIGH
  float slotCenterDeg[NUM_SLOTS]; // Custom center angle (0..359°) per slot from Slot 1 = 0°
  uint8_t alarmCount;
  uint32_t syncedRevision;      // Confirms latest alarm sync revision from app
  uint32_t syncedSlotsRevision; // Confirms latest 8-slot medicine assignment revision
  int32_t tzOffsetSec;          // Local timezone offset from UTC in seconds
  char apiKey[32];              // Permanent user API key ("SMD-...")
  char lastCmdReqId[32];        // Persisted last manualCommand requestId
  char activeReqId[32];         // Active operation requestId
  char lastResult[32];          // Last mechanical execution outcome
  SlotData slots[NUM_SLOTS];
  AlarmEntry alarms[MAX_ALARMS];
  uint8_t checksum;
};
static_assert(sizeof(PersistedState) <= EEPROM_SIZE, "PersistedState exceeds EEPROM_SIZE");

struct SlotJob {
  uint8_t slotIdx; // 0..7
  char source[16];
  char requestId[32];
  bool isManualCmd;
};

struct PendingHistoryEvent {
  uint8_t slotNumber;
  char medicineName[20];
  uint8_t scheduledQty;
  uint8_t dispensedQty;
  char source[16];
  char status[16];
  char dateStr[16];
  uint32_t epochSec;
};

enum class DispenseState : uint8_t {
  IDLE = 0,
  VALIDATE_COMMAND,
  CLOSE_GATE_INITIAL,
  WAIT_GATE_CLOSED,
  CHECK_POSITION,
  CALCULATE_MOVEMENT,
  PERSIST_MOVEMENT_START,
  ROTOR_START,
  ROTOR_RUNNING,
  ROTOR_STOP,
  ROTOR_SETTLING,
  PERSIST_POSITION,
  GATE_OPENING,
  GATE_OPEN_HOLD,
  GATE_CLOSING,
  GATE_CLOSE_SETTLING,
  COMPLETE,
  FAULT,
  POSITION_UNKNOWN_STATE,
  OUTCOME_UNKNOWN
};

enum CloudState : uint8_t {
  CLOUD_NO_KEY = 0,
  CLOUD_WAIT_WIFI,
  CLOUD_SYNCING,
  CLOUD_OK,
  CLOUD_REVOKED,
  CLOUD_ERROR
};

// Hardware & Runtime Globals
RTC_DS3231 rtc;
uint32_t rtcUnixTime = 1797724800UL; // 2026-12-20 00:00:00 fallback
bool i2cBusReady = false;
bool rtcHealthy = false;
bool rtcTimeAuthoritative = true;
unsigned long lastRtcPollMs = 0;

DateTime currentRtcNow() {
  return DateTime(rtcUnixTime);
}

Servo rotorServo; // 360° continuous rotation servo (D5 / GPIO 14)
Servo gateServo;  // 180° positional gate servo (D7 / GPIO 13)
DispenseState dispenseState = DispenseState::IDLE;
WheelPosition wheelPos{1U, 1U, 0U, 0.0f, 0.0f, 0.0f, 0.0f, 0UL, 0UL, false, POSITION_ESTIMATED};
uint8_t currentSlotIdx = 0;
int8_t activeSlot = -1;
uint8_t previousSlotIdx = 0;
uint8_t targetSlotIdx = 0;
bool rotorInvertDir = false;
bool lastMoveWasCw = true;
bool gateShakeDone = false;
bool gateCommandedOpen = false;
bool rotorBrakeDetached = false;
unsigned long rotationDurationMs = 0;
unsigned long servoStateMs = 0;
uint32_t fsmStateEnteredAt = 0;
uint32_t gateCycleStartMs = 0;
uint32_t cmdReceivedMs = 0;
uint32_t lastActualRotorMs = 0;
uint32_t lastStopDelayMs = 0;
char pendingManualAckStatus[28] = "";
bool hasPendingManualAck = false;
uint8_t targetIrPulses = 0;
uint8_t irPulseCount = 0;
uint8_t irRetryCount = 0;
bool irPrevDetected = false;
bool irLeftStartMark = false;
unsigned long lastIrEdgeMs = 0;
unsigned long totalMoveStartMs = 0;
unsigned long recoveryBackMs = 0;
unsigned long recoveryForwardMs = 0;
bool recoveringBackToPrevious = false;

ESP8266WebServer localServer(80);
bool localServerStarted = false;
BearSSL::WiFiClientSecure sharedTlsClient;
bool sharedTlsInit = false;
bool cloudRevCheckToggle = false;

PersistedState state{};
AlarmEntry parsedAlarmsScratch[MAX_ALARMS]{}; // Global to protect 4 KB ESP8266 stack

SlotJob jobQueue[MAX_SLOT_JOBS]{};
uint8_t jobHead = 0, jobTail = 0, jobCount = 0;
SlotJob activeJob{};

PendingHistoryEvent eventQueue[MAX_PENDING_EVENTS]{};
uint8_t eventHead = 0, eventTail = 0, eventCount = 0;

// Shared static buffers for zero-fragmentation HTTP/JSON formatting
char urlBuf[256];
char jsonBuf[768];

bool wifiConfigured = false;
bool wifiWasConnected = false;
bool forceCloudSync = false;
bool apiKeyRevoked = false;
bool serialHeartbeatEnabled = true;
CloudState cloudState = CLOUD_NO_KEY;
int lastHttpCode = 0;
unsigned long lastCloudSyncMs = 0;
unsigned long lastRevCheckMs = 0;
unsigned long lastTimeSyncMs = 0;
unsigned long lastCloudHeartbeatMs = 0;
unsigned long lastAutoPairMs = 0;
uint32_t lastAppliedRtcSyncEpoch = 0;
uint8_t cloudFailCount = 0;
unsigned long lastKeyVerifyMs = 0;
unsigned long lastCloudErrLogMs = 0;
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
  digitalWrite(PIN_STATUS_LED, on ? LOW : HIGH); // Active LOW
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
  if (isMechanicalActive()) {
    if (nowMs - lastLedMs >= 150UL) {
      lastLedMs = nowMs;
      setStatusLed(!ledState);
    }
    return;
  }
  // Double-quick feel when cloud is OK, slow heartbeat otherwise
  unsigned long onMs = (cloudState == CLOUD_OK) ? 120UL : 50UL;
  unsigned long offMs = (cloudState == CLOUD_OK) ? 1880UL : 1950UL;
  unsigned long interval = ledState ? onMs : offMs;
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

const char* slotDisplayName(uint8_t slotIdx) {
  if (slotIdx < NUM_SLOTS && state.slots[slotIdx].name[0] != '\0') {
    return state.slots[slotIdx].name;
  }
  return "Unassigned";
}

void logCloudError(const __FlashStringHelper* op, int code) {
  lastHttpCode = code;
  if (cloudFailCount < 255) ++cloudFailCount;
  if (code == 401 || code == 403) {
    cloudState = CLOUD_REVOKED;
  } else if (cloudFailCount >= 3) {
    cloudState = CLOUD_ERROR;
  }
  unsigned long nowMs = millis();
  if (nowMs - lastCloudErrLogMs >= CLOUD_ERR_LOG_INTERVAL_MS || lastCloudErrLogMs == 0) {
    lastCloudErrLogMs = nowMs;
    Serial.print(F("[CLOUD] "));
    Serial.print(op);
    Serial.print(F(" failed (HTTP/ERR="));
    Serial.print(code);
    if (code == 401 || code == 403) {
      Serial.print(F(" — check Firebase RTDB rules / API key"));
    } else if (code < 0) {
      Serial.print(F(" — TLS/network timeout"));
    }
    Serial.println(F(")"));
  }
}

// =============================================================================
// 5. EEPROM PERSISTENCE HELPERS (Single Buffer, XOR Checksummed)
// =============================================================================
uint8_t computeChecksumV1(const PersistedStateV1& s) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&s);
  uint8_t sum = 0x5AU;
  for (size_t i = 0; i < offsetof(PersistedStateV1, checksum); ++i) {
    sum ^= bytes[i];
  }
  return sum;
}

bool isValidStateV1(const PersistedStateV1& s) {
  return s.magic == EEPROM_MAGIC_V1 &&
         s.checksum == computeChecksumV1(s) &&
         s.alarmCount <= MAX_ALARMS &&
         s.servoMsPerSlot >= 30U && s.servoMsPerSlot <= 2000U &&
         s.year >= 2024U && s.year <= 2099U &&
         s.month >= 1U && s.month <= 12U &&
         s.day >= 1U && s.day <= 31U &&
         s.tzOffsetSec >= -50400 && s.tzOffsetSec <= 50400;
}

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
         s.storageVersion == EEPROM_STORAGE_VERSION &&
         s.checksum == computeChecksum(s) &&
         s.alarmCount <= MAX_ALARMS &&
         s.servoMsPerSlot >= 30U && s.servoMsPerSlot <= 2000U &&
         s.year >= 2024U && s.year <= 2099U &&
         s.month >= 1U && s.month <= 12U &&
         s.day >= 1U && s.day <= 31U &&
         s.tzOffsetSec >= -50400 && s.tzOffsetSec <= 50400;
}

void rebuildMaskFromSlots() {
  uint8_t mask = 0;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    if (state.slots[i].filled) mask |= static_cast<uint8_t>(1U << i);
  }
  state.slotFilledMask = mask;
}

void applyMaskToSlots(uint8_t mask) {
  state.slotFilledMask = mask;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    state.slots[i].filled = ((mask & (1U << i)) != 0) ? 1U : 0U;
  }
}

uint8_t countFilledSlots() {
  uint8_t cnt = 0;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    if (state.slots[i].filled) ++cnt;
  }
  return cnt;
}

float normalizeAngle(float angle) {
  if (!isfinite(angle)) return 0.0f;
  angle = fmodf(angle, 360.0f);
  if (angle < 0.0f) {
    angle += 360.0f;
  }
  if (angle >= 360.0f) {
    angle -= 360.0f;
  }
  return angle;
}

float shortestAngularDifference(float currentAngle, float targetAngle) {
  float diff = normalizeAngle(targetAngle - currentAngle + 180.0f) - 180.0f;
  // Keep exact 180° consistent as +180° (CW)
  if (diff <= -179.99f) {
    diff = 180.0f;
  }
  return diff;
}

bool repairSlotAnglesIfCorrupt() {
  bool invalid = false;
  bool allSame = true;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    if (!isfinite(state.slotCenterDeg[i]) || state.slotCenterDeg[i] < 0.0f || state.slotCenterDeg[i] >= 360.0f) {
      invalid = true;
    }
    if (i > 0 && fabsf(state.slotCenterDeg[i] - state.slotCenterDeg[0]) > 0.01f) {
      allSame = false;
    }
  }
  if (!invalid && !allSame) return false;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    state.slotCenterDeg[i] = static_cast<float>(i) * 45.0f;
  }
  Serial.println(F("[EEPROM] Repaired invalid slot angle table to 0,45,...315 degrees."));
  return true;
}

void syncWheelPosFromState() {
  currentSlotIdx = state.lastSlotIdx % NUM_SLOTS;
  previousSlotIdx = state.previousSlotIdx % NUM_SLOTS;
  wheelPos.currentSlot = static_cast<uint8_t>(currentSlotIdx + 1U);
  wheelPos.previousSlot = static_cast<uint8_t>(previousSlotIdx + 1U);
  wheelPos.targetSlot = 0U;
  wheelPos.currentAngle = normalizeAngle(state.slotCenterDeg[currentSlotIdx]);
  wheelPos.targetAngle = wheelPos.currentAngle;
  wheelPos.movementStartAngle = wheelPos.currentAngle;
  wheelPos.signedMovementAngle = 0.0f;
  wheelPos.movementStartedAt = 0UL;
  wheelPos.plannedMovementDuration = 0UL;
  wheelPos.movementInProgress = false;
  if (state.positionConfidence >= POSITION_MANUALLY_CONFIRMED) {
    wheelPos.confidence = POSITION_MANUALLY_CONFIRMED;
  } else if (state.positionConfidence == POSITION_ESTIMATED) {
    wheelPos.confidence = POSITION_ESTIMATED;
  } else {
    wheelPos.confidence = POSITION_UNKNOWN;
  }
}

bool saveState() {
  state.magic = EEPROM_MAGIC;
  state.storageVersion = EEPROM_STORAGE_VERSION;
  rebuildMaskFromSlots();
  state.checksum = computeChecksum(state);
  EEPROM.put(0, state);
  bool ok = EEPROM.commit();
  yield();
  if (!ok) {
    Serial.println(F("[EEPROM] ERROR: commit failed!"));
  }
  return ok;
}

void initDefaultState() {
  DateTime seed = rtcHealthy ? currentRtcNow() : DateTime(2026, 12, 20, 0, 0, 0);
  memset(&state, 0, sizeof(state));
  state.magic = EEPROM_MAGIC;
  state.storageVersion = EEPROM_STORAGE_VERSION;
  state.year = seed.year();
  state.month = seed.month();
  state.day = seed.day();
  state.triggeredMask = 0;
  state.servoMsPerSlot = DEFAULT_360_MS_PER_SLOT;
  state.servoCwMsPerSlot = DEFAULT_360_MS_PER_SLOT;
  state.servoCcwMsPerSlot = DEFAULT_360_MS_PER_SLOT;
  state.servoStopUs = DEFAULT_360_STOP_US;
  state.servoCwUs = DEFAULT_360_CW_US;
  state.servoCcwUs = DEFAULT_360_CCW_US;
  state.rotorStartupMs = DEFAULT_360_STARTUP_MS;
  state.gateClosedAngle = DEFAULT_GATE_CLOSED_ANGLE;
  state.gateOpenAngle = DEFAULT_GATE_OPEN_ANGLE;
  state.lastSlotIdx = 0;
  state.previousSlotIdx = 0;
  state.activeTargetSlotIdx = 0;
  state.moveInProgress = 0;
  state.gateInProgress = 0;
  state.positionConfidence = POSITION_ESTIMATED;
  state.lastCmdReqId[0] = '\0';
  state.activeReqId[0] = '\0';
  snprintf(state.lastResult, sizeof(state.lastResult), "READY");
  state.irEnabled = 0;     // Disabled until D6 IR sensor is wired (pure timed 45° mode)
  state.irActiveLow = 1;   // TCRT5000/FC-51 DO is LOW when marker detected (for future IR use)
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    state.slotCenterDeg[i] = static_cast<float>(i) * 45.0f;
  }
  state.syncedRevision = 0;
  state.syncedSlotsRevision = 0;
  state.tzOffsetSec = DEFAULT_TZ_OFFSET_SEC;
  snprintf(state.apiKey, sizeof(state.apiKey), "%s", USER_API_KEY);

  // Sensible starter names matching Android App defaults (Slots 4..8 empty & ready to customize)
  snprintf(state.slots[0].name, sizeof(SlotData::name), "Paracetamol");
  snprintf(state.slots[0].dosage, sizeof(SlotData::dosage), "500mg");
  state.slots[0].filled = 1;

  snprintf(state.slots[1].name, sizeof(SlotData::name), "Probiotic");
  snprintf(state.slots[1].dosage, sizeof(SlotData::dosage), "250mg");
  state.slots[1].filled = 1;

  snprintf(state.slots[2].name, sizeof(SlotData::name), "Vitamin D3");
  snprintf(state.slots[2].dosage, sizeof(SlotData::dosage), "1000IU");
  state.slots[2].filled = 1;

  rebuildMaskFromSlots();
  state.alarmCount = 0;
  activeSlot = -1;
  targetSlotIdx = 0;
  dispenseState = DispenseState::IDLE;
  syncWheelPosFromState();
  saveState();
}

void migrateFromV1(const PersistedStateV1& v1) {
  memset(&state, 0, sizeof(state));
  state.magic = EEPROM_MAGIC;
  state.storageVersion = EEPROM_STORAGE_VERSION;
  state.year = v1.year;
  state.month = v1.month;
  state.day = v1.day;
  state.slotFilledMask = v1.slotFilledMask;
  state.triggeredMask = v1.triggeredMask;
  state.servoMsPerSlot = v1.servoMsPerSlot;
  state.servoCwMsPerSlot = v1.servoCwMsPerSlot;
  state.servoCcwMsPerSlot = v1.servoCcwMsPerSlot;
  state.servoStopUs = v1.servoStopUs;
  state.servoCwUs = v1.servoCwUs;
  state.servoCcwUs = v1.servoCcwUs;
  state.rotorStartupMs = v1.rotorStartupMs;
  state.gateClosedAngle = v1.gateClosedAngle;
  state.gateOpenAngle = v1.gateOpenAngle;
  state.lastSlotIdx = v1.lastSlotIdx % NUM_SLOTS;
  state.previousSlotIdx = state.lastSlotIdx;
  state.activeTargetSlotIdx = state.lastSlotIdx;
  state.moveInProgress = v1.moveInProgress;
  state.gateInProgress = 0;
  state.positionConfidence = (v1.positionConfidence <= 2U) ? v1.positionConfidence : POSITION_ESTIMATED;
  state.rotorInvertDir = v1.rotorInvertDir;
  state.irEnabled = v1.irEnabled;
  state.irActiveLow = v1.irActiveLow;
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    state.slotCenterDeg[i] = static_cast<float>(v1.slotCenterDeg[i] % 360U);
  }
  state.alarmCount = v1.alarmCount;
  state.syncedRevision = v1.syncedRevision;
  state.syncedSlotsRevision = v1.syncedSlotsRevision;
  state.tzOffsetSec = v1.tzOffsetSec;
  memcpy(state.apiKey, v1.apiKey, sizeof(state.apiKey));
  memcpy(state.lastCmdReqId, v1.lastCmdReqId, sizeof(state.lastCmdReqId));
  snprintf(state.lastResult, sizeof(state.lastResult), "MIGRATED_V2");
  memcpy(state.slots, v1.slots, sizeof(state.slots));
  memcpy(state.alarms, v1.alarms, sizeof(state.alarms));
  saveState();
  Serial.println(F("[EEPROM] Migrated v1 state to v2 (preserved API key, slots, alarms & calibration)."));
}

void loadState() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.get(0, state);
  bool loadedOk = isValidState(state);
  if (!loadedOk) {
    PersistedStateV1 v1{};
    EEPROM.get(0, v1);
    if (isValidStateV1(v1)) {
      migrateFromV1(v1);
      loadedOk = true;
    }
  }

  if (loadedOk) {
    rebuildMaskFromSlots();
    bool repairedAngles = repairSlotAnglesIfCorrupt();
    bool repairedCal = false;
    if (state.servoCwMsPerSlot < 30U || state.servoCwMsPerSlot > 2000U) { state.servoCwMsPerSlot = state.servoMsPerSlot; repairedCal = true; }
    if (state.servoCcwMsPerSlot < 30U || state.servoCcwMsPerSlot > 2000U) { state.servoCcwMsPerSlot = state.servoMsPerSlot; repairedCal = true; }
    if (state.servoStopUs < 1400U || state.servoStopUs > 1600U) { state.servoStopUs = DEFAULT_360_STOP_US; repairedCal = true; }
    if (state.servoCwUs < 1000U || state.servoCwUs > 1480U) { state.servoCwUs = DEFAULT_360_CW_US; repairedCal = true; }
    if (state.servoCcwUs < 1520U || state.servoCcwUs > 2000U) { state.servoCcwUs = DEFAULT_360_CCW_US; repairedCal = true; }
    if (state.rotorStartupMs > 150U) { state.rotorStartupMs = DEFAULT_360_STARTUP_MS; repairedCal = true; }
    if (state.gateClosedAngle > 180U) { state.gateClosedAngle = DEFAULT_GATE_CLOSED_ANGLE; repairedCal = true; }
    if (state.gateOpenAngle > 180U) { state.gateOpenAngle = DEFAULT_GATE_OPEN_ANGLE; repairedCal = true; }
    if (repairedAngles || repairedCal) saveState();

    rotorInvertDir = (state.rotorInvertDir != 0);
    snprintf(lastManualCmdId, sizeof(lastManualCmdId), "%s", state.lastCmdReqId);

    if (state.moveInProgress != 0) {
      state.moveInProgress = 0;
      state.gateInProgress = 0;
      state.positionConfidence = POSITION_UNKNOWN;
      snprintf(state.lastResult, sizeof(state.lastResult), "POSITION_UNKNOWN");
      saveState();
      dispenseState = DispenseState::POSITION_UNKNOWN_STATE;
      Serial.println(F("[BOOT] Interrupted movement detected"));
      Serial.println(F("[POSITION] Position confidence=UNKNOWN"));
      Serial.println(F("[SAFETY] Manual reconciliation required (run HOME or SETPOS <1..8>)"));
    } else if (state.gateInProgress != 0) {
      state.gateInProgress = 0;
      snprintf(state.lastResult, sizeof(state.lastResult), "OUTCOME_UNKNOWN");
      saveState();
      dispenseState = DispenseState::OUTCOME_UNKNOWN;
      Serial.println(F("[BOOT] Interrupted gate cycle detected — dispensing outcome unknown"));
      Serial.println(F("[SAFETY] Do not auto-retry; verify pill & run CLEARFAULT or SETPOS <1..8>"));
    } else {
      dispenseState = (state.positionConfidence == POSITION_UNKNOWN)
                          ? DispenseState::POSITION_UNKNOWN_STATE
                          : DispenseState::IDLE;
    }

    syncWheelPosFromState();
    Serial.print(F("[EEPROM] Loaded 8-slot state (mask=0x"));
    Serial.print(state.slotFilledMask, HEX);
    Serial.print(F(", loaded="));
    Serial.print(countFilledSlots());
    Serial.print(F("/8, slot="));
    Serial.print(wheelPos.currentSlot);
    Serial.print(F(", alarms="));
    Serial.print(state.alarmCount);
    Serial.print(F(", tuneCW="));
    Serial.print(state.servoCwMsPerSlot);
    Serial.print(F("/CCW="));
    Serial.print(state.servoCcwMsPerSlot);
    Serial.println(F(" ms/45°)"));
  } else {
    Serial.println(F("[EEPROM] Initializing default 8-slot v3.15 state."));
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
  pinMode(PIN_I2C_SDA, INPUT_PULLUP);
  pinMode(PIN_I2C_SCL, INPUT_PULLUP);
  delay(5);
  if (digitalRead(PIN_I2C_SDA) == LOW || digitalRead(PIN_I2C_SCL) == LOW) {
    i2cBusReady = false;
    rtcHealthy = false;
    Serial.println(F("[RTC] WARNING: D2(SDA) or D1(SCL) stuck LOW — check RTC wiring!"));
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
// 7. DUAL-SERVO CONTROLLER (360° Wheel + D6 IR Sensor + 180° Lid/Slot Gate)
// =============================================================================
#if ENABLE_IR_SLOT_SENSOR
bool readIrDetected() {
  int raw = digitalRead(PIN_IR_SLOT_SENSOR);
  return state.irActiveLow ? (raw == LOW) : (raw == HIGH);
}
#endif

void initServos() {
#if ENABLE_IR_SLOT_SENSOR
  pinMode(PIN_IR_SLOT_SENSOR, INPUT_PULLUP);
#endif
  pinMode(PIN_SERVO_ROTATE, OUTPUT);
  digitalWrite(PIN_SERVO_ROTATE, LOW);
  pinMode(PIN_SERVO_GATE, OUTPUT);
  digitalWrite(PIN_SERVO_GATE, LOW);
  activeSlot = -1;
  gateCommandedOpen = false;
  rotorBrakeDetached = true;
  dispenseState = DispenseState::IDLE;
  Serial.println(F("[SERVO] Ready & detached (D5=360° Wheel [Calibrated Open-Loop], D7=180° Gate)."));
}

void parkGateClosedOnBoot() {
  gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  gateServo.write(state.gateClosedAngle);
  unsigned long startMs = millis();
  while (millis() - startMs < 280UL) {
    yield();
  }
  gateServo.detach();
  digitalWrite(PIN_SERVO_GATE, LOW);
  gateCommandedOpen = false;
  Serial.print(F("[SERVO] Boot init: 180° Gate parked CLOSED at "));
  Serial.print(state.gateClosedAngle);
  Serial.print(F("° | 360° Wheel Slot "));
  Serial.print(wheelPos.currentSlot);
  Serial.print(F("/8 ("));
  Serial.print(wheelPos.currentAngle, 1);
  Serial.println(F("°)"));
}

void parkWheelStoppedSafe() {
  rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  rotorServo.writeMicroseconds(state.servoStopUs);
  unsigned long startMs = millis();
  while (millis() - startMs < ROTOR_BRAKE_MS) {
    yield();
  }
  rotorServo.detach();
  digitalWrite(PIN_SERVO_ROTATE, LOW);
  rotorBrakeDetached = true;
  wheelPos.movementInProgress = false;
}

bool elapsedMs(uint32_t now, uint32_t startedAt, uint32_t duration) {
  return static_cast<uint32_t>(now - startedAt) >= duration;
}

bool isMechanicalActive() {
  return dispenseState != DispenseState::IDLE &&
         dispenseState != DispenseState::FAULT &&
         dispenseState != DispenseState::POSITION_UNKNOWN_STATE &&
         dispenseState != DispenseState::OUTCOME_UNKNOWN;
}

bool isDispenserBusy() {
  return dispenseState != DispenseState::IDLE;
}

bool mechanicalNetworkWindowAvailable() {
  return !isMechanicalActive();
}

uint8_t currentSlotNumber() {
  // Always return the last completed estimated slot, never the in-flight target slot.
  return (wheelPos.currentSlot >= 1U && wheelPos.currentSlot <= NUM_SLOTS)
             ? wheelPos.currentSlot
             : static_cast<uint8_t>((currentSlotIdx % NUM_SLOTS) + 1U);
}

const char* positionConfidenceString() {
  switch (wheelPos.confidence) {
    case POSITION_MANUALLY_CONFIRMED: return "MANUALLY_CONFIRMED";
    case POSITION_ESTIMATED:          return "ESTIMATED";
    default:                          return "UNKNOWN";
  }
}

const char* fsmStateString() {
  switch (dispenseState) {
    case DispenseState::IDLE:                   return "IDLE";
    case DispenseState::VALIDATE_COMMAND:       return "VALIDATE_COMMAND";
    case DispenseState::CLOSE_GATE_INITIAL:     return "CLOSE_GATE_INITIAL";
    case DispenseState::WAIT_GATE_CLOSED:       return "WAIT_GATE_CLOSED";
    case DispenseState::CHECK_POSITION:         return "CHECK_POSITION";
    case DispenseState::CALCULATE_MOVEMENT:     return "CALCULATE_MOVEMENT";
    case DispenseState::PERSIST_MOVEMENT_START: return "PERSIST_MOVEMENT_START";
    case DispenseState::ROTOR_START:            return "ROTOR_START";
    case DispenseState::ROTOR_RUNNING:          return "ROTOR_RUNNING";
    case DispenseState::ROTOR_STOP:             return "ROTOR_STOP";
    case DispenseState::ROTOR_SETTLING:         return "ROTOR_SETTLING";
    case DispenseState::PERSIST_POSITION:       return "PERSIST_POSITION";
    case DispenseState::GATE_OPENING:           return "GATE_OPENING";
    case DispenseState::GATE_OPEN_HOLD:         return "GATE_OPEN_HOLD";
    case DispenseState::GATE_CLOSING:           return "GATE_CLOSING";
    case DispenseState::GATE_CLOSE_SETTLING:    return "GATE_CLOSE_SETTLING";
    case DispenseState::COMPLETE:               return "COMPLETE";
    case DispenseState::FAULT:                  return "FAULT";
    case DispenseState::POSITION_UNKNOWN_STATE: return "POSITION_UNKNOWN";
    case DispenseState::OUTCOME_UNKNOWN:        return "OUTCOME_UNKNOWN";
    default:                                    return "UNKNOWN";
  }
}

void transitionTo(DispenseState next) {
  if (dispenseState != next) {
    Serial.print(F("[FSM] "));
    Serial.print(fsmStateString());
    Serial.print(F(" -> "));
    dispenseState = next;
    fsmStateEnteredAt = millis();
    Serial.println(fsmStateString());
  } else {
    fsmStateEnteredAt = millis();
  }
}

bool isRotorCalibrationValid(RotorCalibration& cal) {
  cal.neutralPulseUs = state.servoStopUs;
  cal.clockwisePulseUs = state.servoCwUs;
  cal.anticlockwisePulseUs = state.servoCcwUs;
  cal.clockwiseMsPer45 = static_cast<float>(
      (state.servoCwMsPerSlot >= 30U && state.servoCwMsPerSlot <= 2000U)
          ? state.servoCwMsPerSlot
          : state.servoMsPerSlot);
  cal.anticlockwiseMsPer45 = static_cast<float>(
      (state.servoCcwMsPerSlot >= 30U && state.servoCcwMsPerSlot <= 2000U)
          ? state.servoCcwMsPerSlot
          : state.servoMsPerSlot);
  uint16_t startup = (state.rotorStartupMs <= 150U) ? state.rotorStartupMs : DEFAULT_360_STARTUP_MS;
  cal.clockwiseStartupMs = startup;
  cal.anticlockwiseStartupMs = startup;
  cal.stopSettleMs = static_cast<uint16_t>(ROTOR_SETTLE_MS);

  return cal.neutralPulseUs >= 1400U && cal.neutralPulseUs <= 1600U &&
         cal.clockwisePulseUs >= 1000U && cal.clockwisePulseUs <= 1480U &&
         cal.anticlockwisePulseUs >= 1520U && cal.anticlockwisePulseUs <= 2000U &&
         cal.clockwiseMsPer45 >= 30.0f && cal.clockwiseMsPer45 <= 2000.0f &&
         cal.anticlockwiseMsPer45 >= 30.0f && cal.anticlockwiseMsPer45 <= 2000.0f;
}

bool planShortestMove(uint8_t targetIdx, float& outSignedDeg, bool& outMoveCw, uint32_t& outDurationMs) {
  if (targetIdx >= NUM_SLOTS) return false;
  RotorCalibration cal{};
  if (!isRotorCalibrationValid(cal)) return false;

  float curAngle = normalizeAngle(wheelPos.currentAngle);
  float tgtAngle = normalizeAngle(state.slotCenterDeg[targetIdx]);
  float signedDeg = shortestAngularDifference(curAngle, tgtAngle);
  float absDeg = fabsf(signedDeg);

  outSignedDeg = signedDeg;
  if (absDeg < 0.5f) {
    outMoveCw = lastMoveWasCw;
    outDurationMs = 0UL;
    return true;
  }

  bool moveCw = rotorInvertDir ? (signedDeg < 0.0f) : (signedDeg > 0.0f);
  float msPer45 = moveCw ? cal.clockwiseMsPer45 : cal.anticlockwiseMsPer45;
  uint16_t startupMs = moveCw ? cal.clockwiseStartupMs : cal.anticlockwiseStartupMs;
  long steadyMs = lroundf((absDeg / 45.0f) * msPer45);
  if (steadyMs <= 0L) return false;

  uint32_t totalMs = static_cast<uint32_t>(steadyMs) + static_cast<uint32_t>(startupMs);
  if (totalMs == 0UL || totalMs > MAX_SINGLE_MOVE_MS) {
    if (totalMs > MAX_SINGLE_MOVE_MS) totalMs = MAX_SINGLE_MOVE_MS;
    else return false;
  }

  outMoveCw = moveCw;
  outDurationMs = totalMs;
  return true;
}

void enterSafeFault(DispenseState faultState, const char* resultLabel, const char* manualAck) {
  if (rotorServo.attached()) {
    rotorServo.writeMicroseconds(state.servoStopUs);
    rotorServo.detach();
  }
  digitalWrite(PIN_SERVO_ROTATE, LOW);
  rotorBrakeDetached = true;
  wheelPos.movementInProgress = false;

  if (gateCommandedOpen || gateServo.attached()) {
    gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    gateServo.write(state.gateClosedAngle);
    unsigned long s = millis();
    while (millis() - s < 250UL) yield();
    gateServo.detach();
  }
  digitalWrite(PIN_SERVO_GATE, LOW);
  gateCommandedOpen = false;

  activeSlot = -1;
  state.moveInProgress = 0U;
  state.gateInProgress = 0U;
  if (faultState == DispenseState::POSITION_UNKNOWN_STATE) {
    wheelPos.confidence = POSITION_UNKNOWN;
    state.positionConfidence = POSITION_UNKNOWN;
  }
  snprintf(state.lastResult, sizeof(state.lastResult), "%s", resultLabel ? resultLabel : "FAULT");
  saveState();

  if (activeJob.isManualCmd && manualAck && manualAck[0] != '\0') {
    snprintf(pendingManualAckStatus, sizeof(pendingManualAckStatus), "%s", manualAck);
    hasPendingManualAck = true;
  }
  forceCloudSync = true;
  transitionTo(faultState);
}

void handleSlotCompleted(uint8_t slotIdx);
SlotJob popSlotJob();

void updateDispenseFSM() {
  const uint32_t now = millis();

  switch (dispenseState) {
    case DispenseState::IDLE:
      if (jobCount > 0) {
        activeJob = popSlotJob();
        cmdReceivedMs = now;
        Serial.print(F("[CMD] Received request | Target=S"));
        Serial.print(activeJob.slotIdx + 1U);
        Serial.print(F(" | Source="));
        Serial.println(activeJob.source);
        transitionTo(DispenseState::VALIDATE_COMMAND);
      }
      break;

    case DispenseState::VALIDATE_COMMAND: {
      if (activeJob.slotIdx >= NUM_SLOTS) {
        Serial.println(F("[CMD] Rejected: invalid target slot."));
        enterSafeFault(DispenseState::FAULT, "REJECTED_BAD_SLOT", "rejected");
        break;
      }
      RotorCalibration cal{};
      if (!isRotorCalibrationValid(cal)) {
        Serial.println(F("[CMD] Rejected: invalid rotor calibration."));
        enterSafeFault(DispenseState::FAULT, "FAULT_BAD_CALIBRATION", "failed");
        break;
      }
      if (wheelPos.confidence == POSITION_UNKNOWN) {
        Serial.println(F("[SAFETY] Position UNKNOWN — manual reconciliation required (HOME or SETPOS <1..8>)."));
        enterSafeFault(DispenseState::POSITION_UNKNOWN_STATE, "POSITION_UNKNOWN", "position_unknown");
        break;
      }
      Serial.println(F("[CMD] Accepted"));
      transitionTo(DispenseState::CLOSE_GATE_INITIAL);
      break;
    }

    case DispenseState::CLOSE_GATE_INITIAL:
      gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
      gateServo.write(state.gateClosedAngle);
      gateCommandedOpen = false;
      Serial.print(F("[GATE] Commanded closed | Angle="));
      Serial.println(state.gateClosedAngle);
      transitionTo(DispenseState::WAIT_GATE_CLOSED);
      break;

    case DispenseState::WAIT_GATE_CLOSED:
      if (elapsedMs(now, fsmStateEnteredAt, GATE_CLOSE_SETTLE_MS)) {
        gateServo.detach();
        digitalWrite(PIN_SERVO_GATE, LOW);
        transitionTo(DispenseState::CHECK_POSITION);
      }
      break;

    case DispenseState::CHECK_POSITION:
      if (wheelPos.confidence == POSITION_UNKNOWN || wheelPos.currentSlot < 1U || wheelPos.currentSlot > NUM_SLOTS) {
        enterSafeFault(DispenseState::POSITION_UNKNOWN_STATE, "POSITION_UNKNOWN", "position_unknown");
        break;
      }
      Serial.print(F("[POSITION] Current=S"));
      Serial.print(wheelPos.currentSlot);
      Serial.print(F(" | Angle="));
      Serial.println(wheelPos.currentAngle, 1);
      Serial.print(F("[POSITION] Target=S"));
      Serial.print(activeJob.slotIdx + 1U);
      Serial.print(F(" | Angle="));
      Serial.println(normalizeAngle(state.slotCenterDeg[activeJob.slotIdx]), 1);
      Serial.print(F("[POSITION] Confidence="));
      Serial.println(positionConfidenceString());
      transitionTo(DispenseState::CALCULATE_MOVEMENT);
      break;

    case DispenseState::CALCULATE_MOVEMENT: {
      float signedDeg = 0.0f;
      bool moveCw = true;
      uint32_t durMs = 0UL;
      if (!planShortestMove(activeJob.slotIdx, signedDeg, moveCw, durMs)) {
        Serial.println(F("[PLAN] Failed to plan valid movement."));
        enterSafeFault(DispenseState::FAULT, "FAULT_PLANNER", "failed");
        break;
      }

      activeSlot = static_cast<int8_t>(activeJob.slotIdx);
      targetSlotIdx = activeJob.slotIdx;
      wheelPos.targetSlot = static_cast<uint8_t>(activeJob.slotIdx + 1U);
      wheelPos.movementStartAngle = wheelPos.currentAngle;
      wheelPos.targetAngle = normalizeAngle(state.slotCenterDeg[activeJob.slotIdx]);
      wheelPos.signedMovementAngle = signedDeg;
      wheelPos.plannedMovementDuration = durMs;
      lastMoveWasCw = moveCw;
      rotationDurationMs = durMs;

      if (durMs == 0UL || fabsf(signedDeg) < 0.5f) {
        Serial.print(F("[PLAN] No wheel movement required (Current=S"));
        Serial.print(wheelPos.currentSlot);
        Serial.print(F(" == Target=S"));
        Serial.print(wheelPos.targetSlot);
        Serial.println(F(")"));
        rotorBrakeDetached = true;
        transitionTo(DispenseState::GATE_OPENING);
      } else {
        Serial.print(F("[PLAN] Delta="));
        Serial.print(signedDeg, 1);
        Serial.println(F("°"));
        Serial.print(F("[PLAN] Direction="));
        Serial.println(moveCw ? F("CW") : F("CCW"));
        Serial.print(F("[PLAN] Duration="));
        Serial.print(durMs);
        Serial.println(F("ms"));
        transitionTo(DispenseState::PERSIST_MOVEMENT_START);
      }
      break;
    }

    case DispenseState::PERSIST_MOVEMENT_START:
      state.activeTargetSlotIdx = activeJob.slotIdx;
      state.moveInProgress = 1U;
      snprintf(state.activeReqId, sizeof(state.activeReqId), "%s", activeJob.requestId);
      wheelPos.movementInProgress = true;
      if (!saveState()) {
        enterSafeFault(DispenseState::FAULT, "FAULT_EEPROM_START", "failed");
        break;
      }
      Serial.println(F("[EEPROM] Movement-start state saved"));
      transitionTo(DispenseState::ROTOR_START);
      break;

    case DispenseState::ROTOR_START: {
      if (gateCommandedOpen) {
        enterSafeFault(DispenseState::FAULT, "FAULT_GATE_INTERLOCK", "failed");
        break;
      }
      int pulseUs = lastMoveWasCw ? static_cast<int>(state.servoCwUs) : static_cast<int>(state.servoCcwUs);
      rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
      rotorServo.writeMicroseconds(state.servoStopUs);
      rotorServo.writeMicroseconds(pulseUs);
      rotorBrakeDetached = false;
      wheelPos.movementStartedAt = millis();
      servoStateMs = wheelPos.movementStartedAt;
      totalMoveStartMs = wheelPos.movementStartedAt;
      Serial.print(F("[ROTOR] Starting "));
      Serial.print(lastMoveWasCw ? F("CW") : F("CCW"));
      Serial.println(F(" movement"));
      Serial.print(F("[ROTOR] PWM="));
      Serial.print(pulseUs);
      Serial.println(F("us"));
      Serial.print(F("[ROTOR] Planned runtime="));
      Serial.print(wheelPos.plannedMovementDuration);
      Serial.println(F("ms"));
      transitionTo(DispenseState::ROTOR_RUNNING);
      break;
    }

    case DispenseState::ROTOR_RUNNING:
      if (gateCommandedOpen) {
        enterSafeFault(DispenseState::FAULT, "FAULT_GATE_INTERLOCK", "failed");
        break;
      }
      if (elapsedMs(now, wheelPos.movementStartedAt, wheelPos.plannedMovementDuration) ||
          elapsedMs(now, wheelPos.movementStartedAt, MAX_SINGLE_MOVE_MS)) {
        lastActualRotorMs = static_cast<uint32_t>(now - wheelPos.movementStartedAt);
        lastStopDelayMs = (lastActualRotorMs > wheelPos.plannedMovementDuration)
                              ? (lastActualRotorMs - wheelPos.plannedMovementDuration)
                              : 0UL;
        transitionTo(DispenseState::ROTOR_STOP);
      }
      break;

    case DispenseState::ROTOR_STOP:
      rotorServo.writeMicroseconds(state.servoStopUs);
      Serial.print(F("[ROTOR] Neutral stop commanded (actual="));
      Serial.print(lastActualRotorMs);
      Serial.print(F("ms, jitter="));
      Serial.print(lastStopDelayMs);
      Serial.println(F("ms)"));
      transitionTo(DispenseState::ROTOR_SETTLING);
      break;

    case DispenseState::ROTOR_SETTLING:
      if (!rotorBrakeDetached && elapsedMs(now, fsmStateEnteredAt, ROTOR_BRAKE_MS)) {
        rotorServo.detach();
        digitalWrite(PIN_SERVO_ROTATE, LOW);
        rotorBrakeDetached = true;
      }
      if (elapsedMs(now, fsmStateEnteredAt, ROTOR_BRAKE_MS + ROTOR_SETTLE_MS)) {
        if (lastStopDelayMs > 600UL) {
          Serial.println(F("[SAFETY] Excessive rotor stop delay — position uncertain!"));
          enterSafeFault(DispenseState::POSITION_UNKNOWN_STATE, "POSITION_UNKNOWN_OVERRUN", "position_unknown");
          break;
        }
        Serial.println(F("[ROTOR] Mechanical settling completed"));
        transitionTo(DispenseState::PERSIST_POSITION);
      }
      break;

    case DispenseState::PERSIST_POSITION:
      wheelPos.previousSlot = wheelPos.currentSlot;
      wheelPos.currentSlot = wheelPos.targetSlot;
      wheelPos.currentAngle = wheelPos.targetAngle;
      wheelPos.confidence = POSITION_ESTIMATED;
      wheelPos.movementInProgress = false;

      previousSlotIdx = currentSlotIdx;
      currentSlotIdx = activeJob.slotIdx;
      state.previousSlotIdx = previousSlotIdx;
      state.lastSlotIdx = currentSlotIdx;
      state.moveInProgress = 0U;
      state.positionConfidence = POSITION_ESTIMATED;
      if (!saveState()) {
        enterSafeFault(DispenseState::FAULT, "FAULT_EEPROM_POS", "failed");
        break;
      }
      Serial.print(F("[POSITION] Previous=S"));
      Serial.println(wheelPos.previousSlot);
      Serial.print(F("[POSITION] CurrentEstimated=S"));
      Serial.println(wheelPos.currentSlot);
      Serial.print(F("[POSITION] EstimatedAngle="));
      Serial.println(wheelPos.currentAngle, 1);
      Serial.println(F("[EEPROM] Estimated position saved"));
      transitionTo(DispenseState::GATE_OPENING);
      break;

    case DispenseState::GATE_OPENING:
      if (wheelPos.movementInProgress || wheelPos.confidence == POSITION_UNKNOWN ||
          rotorServo.attached() || !rotorBrakeDetached) {
        enterSafeFault(DispenseState::FAULT, "FAULT_GATE_PRECONDITION", "failed");
        break;
      }
      state.gateInProgress = 1U;
      if (!saveState()) {
        enterSafeFault(DispenseState::FAULT, "FAULT_EEPROM_GATE", "failed");
        break;
      }
      gateShakeDone = false;
      gateCommandedOpen = true;
      gateCycleStartMs = now;
      gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
      gateServo.write(state.gateOpenAngle);
      Serial.print(F("[GATE] Opening | Angle="));
      Serial.println(state.gateOpenAngle);
      transitionTo(DispenseState::GATE_OPEN_HOLD);
      break;

    case DispenseState::GATE_OPEN_HOLD: {
      uint32_t heldMs = static_cast<uint32_t>(now - fsmStateEnteredAt);
      if (!gateShakeDone && heldMs >= GATE_SHAKE_AT_MS) {
        gateShakeDone = true;
        int shakeAngle = (state.gateOpenAngle <= 155) ? (state.gateOpenAngle + 20) : (state.gateOpenAngle - 20);
        gateServo.write(shakeAngle);
      } else if (gateShakeDone && heldMs >= (GATE_SHAKE_AT_MS + 110UL) && heldMs < GATE_OPEN_HOLD_MS) {
        gateServo.write(state.gateOpenAngle);
      } else if (heldMs >= GATE_OPEN_HOLD_MS) {
        gateServo.write(state.gateClosedAngle);
        gateCommandedOpen = false;
        Serial.print(F("[GATE] Closing | Angle="));
        Serial.println(state.gateClosedAngle);
        transitionTo(DispenseState::GATE_CLOSING);
      }
      break;
    }

    case DispenseState::GATE_CLOSING:
      transitionTo(DispenseState::GATE_CLOSE_SETTLING);
      break;

    case DispenseState::GATE_CLOSE_SETTLING:
      if (elapsedMs(now, fsmStateEnteredAt, GATE_CLOSE_SETTLE_MS)) {
        gateServo.detach();
        digitalWrite(PIN_SERVO_GATE, LOW);
        state.gateInProgress = 0U;
        transitionTo(DispenseState::COMPLETE);
      }
      break;

    case DispenseState::COMPLETE: {
      uint8_t finishedSlot = activeJob.slotIdx;
      activeSlot = -1;
      snprintf(state.lastResult, sizeof(state.lastResult), "MECHANICAL_CYCLE_COMPLETED");
      handleSlotCompleted(finishedSlot);
      if (activeJob.isManualCmd) {
        snprintf(pendingManualAckStatus, sizeof(pendingManualAckStatus), "completed");
        hasPendingManualAck = true;
      }
      Serial.print(F("[CMD] Mechanical cycle completed (gateMs="));
      Serial.print(static_cast<uint32_t>(now - gateCycleStartMs));
      Serial.println(F("ms)"));
      forceCloudSync = true;
      transitionTo(DispenseState::IDLE);
      break;
    }

    case DispenseState::FAULT:
    case DispenseState::POSITION_UNKNOWN_STATE:
    case DispenseState::OUTCOME_UNKNOWN:
      break;
  }
}

void moveGateManual(bool openGate) {
  if (isMechanicalActive()) {
    Serial.println(F("[GATE-180] Busy — wait for active dispense cycle."));
    return;
  }
  gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  gateServo.write(openGate ? state.gateOpenAngle : state.gateClosedAngle);
  gateCommandedOpen = openGate;
  delay(450);
  gateServo.detach();
  digitalWrite(PIN_SERVO_GATE, LOW);
  Serial.println(openGate ? F("[GATE-180] Manually OPENED.") : F("[GATE-180] Manually CLOSED."));
}

void jogRotorMs(int32_t signedMs) {
  if (isMechanicalActive() || signedMs == 0) return;
  parkGateClosedOnBoot();
  int pulseUs = (signedMs > 0) ? static_cast<int>(state.servoCwUs) : static_cast<int>(state.servoCcwUs);
  uint32_t dur = static_cast<uint32_t>((signedMs > 0) ? signedMs : -signedMs);
  if (dur > 3000U) dur = 3000U;

  rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  rotorServo.writeMicroseconds(state.servoStopUs);
  rotorServo.writeMicroseconds(pulseUs);
  unsigned long startMs = millis();
  while (millis() - startMs < dur) {
    yield();
    delay(5);
  }
  rotorServo.writeMicroseconds(state.servoStopUs);
  delay(ROTOR_BRAKE_MS);
  rotorServo.detach();
  digitalWrite(PIN_SERVO_ROTATE, LOW);

  wheelPos.confidence = POSITION_UNKNOWN;
  state.positionConfidence = POSITION_UNKNOWN;
  snprintf(state.lastResult, sizeof(state.lastResult), "JOG_POSITION_UNKNOWN");
  saveState();
  dispenseState = DispenseState::POSITION_UNKNOWN_STATE;
  forceCloudSync = true;

  Serial.print(F("[ROTOR-360] Jogged "));
  Serial.print(signedMs);
  Serial.println(F(" ms. Position=UNKNOWN (run HOME or SETPOS <1..8> after alignment)."));
}

void moveRotorToSlotTest(uint8_t slotIdx) {
  if (isDispenserBusy() || slotIdx >= NUM_SLOTS) {
    Serial.println(F("[ROTOR-360] Busy/faulted or invalid slot (1..8)."));
    return;
  }
  if (wheelPos.confidence == POSITION_UNKNOWN) {
    Serial.println(F("[ROTOR-360] Position UNKNOWN — run HOME or SETPOS <1..8> first."));
    return;
  }

  float signedDeg = 0.0f;
  bool moveCw = true;
  uint32_t durMs = 0UL;
  if (!planShortestMove(slotIdx, signedDeg, moveCw, durMs)) {
    Serial.println(F("[GOTO] Invalid calibration or target."));
    return;
  }
  if (durMs == 0UL || fabsf(signedDeg) < 0.5f) {
    Serial.print(F("[GOTO] Already at Slot "));
    Serial.print(slotIdx + 1);
    Serial.print(F("/8 ("));
    Serial.print(wheelPos.currentAngle, 1);
    Serial.println(F("°)."));
    return;
  }

  parkGateClosedOnBoot();
  state.moveInProgress = 1U;
  state.activeTargetSlotIdx = slotIdx;
  saveState();

  int pulseUs = moveCw ? static_cast<int>(state.servoCwUs) : static_cast<int>(state.servoCcwUs);
  rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
  rotorServo.writeMicroseconds(state.servoStopUs);
  rotorServo.writeMicroseconds(pulseUs);
  unsigned long startMs = millis();
  while (millis() - startMs < durMs) {
    yield();
    delay(2);
  }
  rotorServo.writeMicroseconds(state.servoStopUs);
  delay(ROTOR_BRAKE_MS);
  rotorServo.detach();
  digitalWrite(PIN_SERVO_ROTATE, LOW);

  wheelPos.previousSlot = wheelPos.currentSlot;
  wheelPos.currentSlot = static_cast<uint8_t>(slotIdx + 1U);
  wheelPos.currentAngle = normalizeAngle(state.slotCenterDeg[slotIdx]);
  wheelPos.confidence = POSITION_ESTIMATED;
  previousSlotIdx = currentSlotIdx;
  currentSlotIdx = slotIdx;
  state.previousSlotIdx = previousSlotIdx;
  state.lastSlotIdx = slotIdx;
  state.moveInProgress = 0U;
  state.positionConfidence = POSITION_ESTIMATED;
  saveState();
  forceCloudSync = true;

  Serial.print(F("[GOTO] Slot "));
  Serial.print(wheelPos.previousSlot);
  Serial.print(F(" -> Slot "));
  Serial.print(wheelPos.currentSlot);
  Serial.print(F(" ("));
  Serial.print(wheelPos.currentAngle, 1);
  Serial.print(F("°) | "));
  Serial.print(moveCw ? F("CW ") : F("CCW "));
  Serial.print(signedDeg, 1);
  Serial.print(F("° | "));
  Serial.print(durMs);
  Serial.println(F(" ms [Gate stayed CLOSED]"));
}

void printAnglesTable() {
  Serial.println(F("\n--- 8-Slot Angle Calibration ---"));
  Serial.print(F("Current Position : Slot "));
  Serial.print(wheelPos.currentSlot);
  Serial.print(F("/8 @ "));
  Serial.print(wheelPos.currentAngle, 1);
  Serial.print(F("° (Confidence="));
  Serial.print(positionConfidenceString());
  Serial.println(')');
  Serial.print(F("Slot Angles      : "));
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    Serial.print('S');
    Serial.print(i + 1);
    Serial.print('=');
    Serial.print(state.slotCenterDeg[i], 1);
    Serial.print(F("° "));
  }
  Serial.println();
  Serial.print(F("360° Pulses      : Stop="));
  Serial.print(state.servoStopUs);
  Serial.print(F("us, CW="));
  Serial.print(state.servoCwUs);
  Serial.print(F("us, CCW="));
  Serial.print(state.servoCcwUs);
  Serial.println(F("us"));
  Serial.print(F("360° Timing      : CW="));
  Serial.print(state.servoCwMsPerSlot);
  Serial.print(F(" ms/45°, CCW="));
  Serial.print(state.servoCcwMsPerSlot);
  Serial.print(F(" ms/45°, Startup="));
  Serial.print(state.rotorStartupMs);
  Serial.print(F(" ms, Dir="));
  Serial.println(rotorInvertDir ? F("INVERTED") : F("NORMAL"));
  Serial.print(F("180° Gate Angles : Closed="));
  Serial.print(state.gateClosedAngle);
  Serial.print(F("°, Open="));
  Serial.print(state.gateOpenAngle);
  Serial.println(F("°\n--------------------------------"));
}

// Manual teach operation for a continuous-rotation wheel. The motor itself
// has no absolute angle feedback, so the user must physically align the
// requested compartment with the drop opening before issuing HOME/TEACH/SETPOS.
void teachWheelPosition(uint8_t slotIdx) {
  if (slotIdx >= NUM_SLOTS) {
    Serial.println(F("[CMD] Usage: TEACH <1..8>"));
    return;
  }
  if (isMechanicalActive()) {
    Serial.println(F("[WHEEL] Busy — wait for the active dispense cycle."));
    return;
  }

  parkGateClosedOnBoot();
  currentSlotIdx = slotIdx;
  previousSlotIdx = slotIdx;
  targetSlotIdx = slotIdx;
  activeSlot = -1;
  state.lastSlotIdx = slotIdx;
  state.previousSlotIdx = slotIdx;
  state.activeTargetSlotIdx = slotIdx;
  state.moveInProgress = 0U;
  state.gateInProgress = 0U;
  state.positionConfidence = POSITION_MANUALLY_CONFIRMED;
  snprintf(state.lastResult, sizeof(state.lastResult), "MANUALLY_CONFIRMED");
  syncWheelPosFromState();
  dispenseState = DispenseState::IDLE;
  saveState();
  forceCloudSync = true;

  Serial.print(F("[WHEEL] Confirmed physical position as Slot "));
  Serial.print(wheelPos.currentSlot);
  Serial.print(F(" at "));
  Serial.print(wheelPos.currentAngle, 1);
  Serial.println(F("° (Confidence=MANUALLY_CONFIRMED)."));
}

void restoreStandardSlotAngles() {
  if (isMechanicalActive()) {
    Serial.println(F("[WHEEL] Busy — wait for the active dispense cycle."));
    return;
  }
  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    state.slotCenterDeg[i] = static_cast<float>(i) * 45.0f;
  }
  syncWheelPosFromState();
  saveState();
  forceCloudSync = true;
  Serial.println(F("[WHEEL] Restored standard slot angles: 0,45,90,135,180,225,270,315°."));
}

// =============================================================================
// 8. SCHEDULER & OFFLINE ALARM QUEUE (Per-Slot Medicine Matching)
// =============================================================================
const char* dispensingStatusString() {
  if (!rtcHealthy) return "rtc_error";
  if (dispenseState == DispenseState::POSITION_UNKNOWN_STATE) return "position_unknown";
  if (dispenseState == DispenseState::OUTCOME_UNKNOWN) return "outcome_unknown";
  if (dispenseState == DispenseState::FAULT) return "fault";
  if (isMechanicalActive() || jobCount > 0) return "dispensing";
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

// Queues primary slotNumber (1..8). For qty > 1 or empty scheduled slot,
// matches additional filled slots with the exact same medicine name.
bool enqueueSlotDispense(uint8_t slotNumber, uint8_t qty, const char* source, bool allowEmptyPrimary, const char* reqId = nullptr, bool isManualCmd = false) {
  if (slotNumber < 1 || slotNumber > NUM_SLOTS || qty == 0) return false;
  if (dispenseState == DispenseState::POSITION_UNKNOWN_STATE ||
      dispenseState == DispenseState::OUTCOME_UNKNOWN ||
      dispenseState == DispenseState::FAULT) {
    Serial.print(F("[SCHED] Rejected dispense while FSM in "));
    Serial.println(fsmStateString());
    return false;
  }
  uint8_t primaryIdx = static_cast<uint8_t>(slotNumber - 1U);
  const char* targetName = state.slots[primaryIdx].name;
  uint8_t queued = 0;

  if ((state.slots[primaryIdx].filled || allowEmptyPrimary) && !isSlotQueued(primaryIdx)) {
    SlotJob j{};
    j.slotIdx = primaryIdx;
    snprintf(j.source, sizeof(j.source), "%s", source ? source : "manual_app");
    snprintf(j.requestId, sizeof(j.requestId), "%s", reqId ? reqId : "");
    j.isManualCmd = isManualCmd;
    pushSlotJob(j);
    ++queued;
  }

  // Fill remaining quantity (or fallback if primary slot empty) from matching medicine slots
  if (queued < qty && targetName[0] != '\0') {
    for (uint8_t i = 0; i < NUM_SLOTS && queued < qty; ++i) {
      if (i == primaryIdx) continue;
      if (state.slots[i].filled &&
          !isSlotQueued(i) &&
          strcasecmp(state.slots[i].name, targetName) == 0) {
        SlotJob j{};
        j.slotIdx = i;
        snprintf(j.source, sizeof(j.source), "%s", source ? source : "rtc_alarm");
        snprintf(j.requestId, sizeof(j.requestId), "%s", reqId ? reqId : "");
        j.isManualCmd = false;
        pushSlotJob(j);
        ++queued;
      }
    }
  }

  if (queued == 0) {
    Serial.print(F("[SCHED] Slot "));
    Serial.print(slotNumber);
    Serial.print(F(" ("));
    Serial.print(slotDisplayName(primaryIdx));
    Serial.println(F(") is empty — no filled matching slot available!"));
    return false;
  }
  return true;
}

void handleSlotCompleted(uint8_t slotIdx) {
  if (slotIdx < NUM_SLOTS) {
    state.slots[slotIdx].filled = 0;
    ++state.slots[slotIdx].givenQty;
    state.lastSlotIdx = static_cast<uint8_t>(currentSlotIdx % NUM_SLOTS);
    saveState();
  }

  PendingHistoryEvent ev{};
  ev.slotNumber = static_cast<uint8_t>(slotIdx + 1U);
  snprintf(ev.medicineName, sizeof(ev.medicineName), "%s", slotDisplayName(slotIdx));
  ev.scheduledQty = 1U;
  ev.dispensedQty = 1U;
  snprintf(ev.source, sizeof(ev.source), "%s", activeJob.source[0] ? activeJob.source : "rtc_alarm");
  snprintf(ev.status, sizeof(ev.status), "completed");
  if (rtcHealthy) {
    DateTime nowDt = currentRtcNow();
    snprintf(ev.dateStr, sizeof(ev.dateStr), "%04u-%02u-%02u", nowDt.year(), nowDt.month(), nowDt.day());
    ev.epochSec = rtcUnixTime;
  } else {
    snprintf(ev.dateStr, sizeof(ev.dateStr), "2026-12-20");
    ev.epochSec = 0;
  }

  pushPendingEvent(ev);
  forceCloudSync = true;
  Serial.print(F("[DROP] Slot "));
  Serial.print(slotIdx + 1);
  Serial.print(F(" ("));
  Serial.print(ev.medicineName);
  Serial.println(F(") dispensed — queued for App telemetry."));
}

void updateScheduler() {
  if (!rtcHealthy || !rtcTimeAuthoritative) return;
  DateTime nowDt = currentRtcNow();

  // Midnight rollover
  if (state.year != nowDt.year() || state.month != nowDt.month() || state.day != nowDt.day()) {
    state.year = nowDt.year();
    state.month = nowDt.month();
    state.day = nowDt.day();
    state.triggeredMask = 0;
    saveState();
  }

  // Evaluate offline RTC alarms (honoring YYYY-MM-DD skipDates)
  if (!isDispenserBusy() && jobCount == 0) {
    char todayBuf[16];
    snprintf(todayBuf, sizeof(todayBuf), "%04u-%02u-%02u", nowDt.year(), nowDt.month(), nowDt.day());
    uint16_t nowMin = static_cast<uint16_t>(nowDt.hour()) * 60U + nowDt.minute();

    for (uint8_t i = 0; i < state.alarmCount && i < MAX_ALARMS; ++i) {
      const AlarmEntry& a = state.alarms[i];
      if (!a.enabled || a.slotNumber < 1 || a.slotNumber > NUM_SLOTS) continue;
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
        char rtcReqId[32];
        snprintf(rtcReqId, sizeof(rtcReqId), "rtc_%lu_%u", static_cast<unsigned long>(rtcUnixTime), static_cast<unsigned>(a.slotNumber));
        enqueueSlotDispense(a.slotNumber, a.quantity, "rtc_alarm", false, rtcReqId, false);
        break;
      }
    }
  }
}

// =============================================================================
// 9. REAL-TIME FIREBASE RTDB TELEMETRY (Optimized TLS + Clear Diagnostics)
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

inline void serviceLanHttp() {
  if (wifiConfigured && localServerStarted && WiFi.status() == WL_CONNECTED) {
    localServer.handleClient();
  }
}

void ensureSharedTlsClient() {
  if (!sharedTlsInit) {
    sharedTlsClient.setInsecure();
    sharedTlsClient.setBufferSizes(2048, 1024);
    sharedTlsClient.setTimeout(HTTPS_TIMEOUT_MS);
    sharedTlsInit = true;
  }
}

int httpsPatchJson(const char* url, const char* body, const __FlashStringHelper* opName) {
  serviceLanHttp();
  ensureSharedTlsClient();

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(true);
  if (!https.begin(sharedTlsClient, url)) {
    sharedTlsClient.stop();
    logCloudError(opName, -100);
    return -100;
  }
  https.addHeader(F("Content-Type"), F("application/json"));
  int code = https.PATCH(reinterpret_cast<uint8_t*>(const_cast<char*>(body)), strlen(body));
  https.end();
  if (code < 200 || code >= 300) {
    sharedTlsClient.stop();
    logCloudError(opName, code);
  }
  serviceLanHttp();
  yield();
  return code;
}

void initWifiAndCloud() {
  WiFi.persistent(false);
  wifiConfigured = checkWifiConfigured();

  if (wifiConfigured) {
    WiFi.mode(WIFI_STA);
    WiFi.setOutputPower(12.0f);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASS);
    Serial.print(F("[WIFI] Connecting to "));
    Serial.println(WIFI_STA_SSID);
  } else {
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
    Serial.println(F("[WIFI] Placeholder SSID — radio OFF (offline DS3231/Serial mode)."));
  }

  if (!isFirebaseReady()) {
    cloudState = CLOUD_NO_KEY;
    Serial.println(F("================================================="));
    Serial.println(F("[ACTION REQUIRED] App sync is PAUSED (no API key)!"));
    Serial.println(F("Open MediKit App -> Settings -> Copy API Key"));
    Serial.println(F("Then type in Serial Monitor: APIKEY SMD-..."));
    Serial.println(F("================================================="));
  } else {
    cloudState = CLOUD_WAIT_WIFI;
  }
}

bool verifyApiKeyActive() {
  if (!hasEnoughHeapForTls() || !buildApiKeyUrl(urlBuf, sizeof(urlBuf), "/status")) return false;

  serviceLanHttp();
  ensureSharedTlsClient();

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(true);
  if (!https.begin(sharedTlsClient, urlBuf)) {
    sharedTlsClient.stop();
    return false;
  }

  int code = https.GET();
  bool revoked = false;
  if (code == HTTP_CODE_OK) {
    String payload = https.getString();
    revoked = (payload.indexOf(F("revoked")) >= 0);
  }
  https.end();
  if (code != HTTP_CODE_OK) {
    sharedTlsClient.stop();
  }
  serviceLanHttp();
  yield();

  if (code == 401 || code == 403) {
    logCloudError(F("APIKEY check"), code);
    return false;
  }
  if (code != HTTP_CODE_OK) return true; // Transient failure — proceed to sync attempt
  if (revoked) {
    if (!apiKeyRevoked) {
      Serial.println(F("[APIKEY] Key revoked in App! Update via: APIKEY <new_key>"));
    }
    apiKeyRevoked = true;
    cloudState = CLOUD_REVOKED;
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

  char ipBuf[20] = "";
  if (WiFi.status() == WL_CONNECTED) {
    IPAddress ip = WiFi.localIP();
    snprintf(ipBuf, sizeof(ipBuf), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  }

  int n = snprintf(jsonBuf, sizeof(jsonBuf),
                   "{\"online\":true,\"lastSeenMs\":{\".sv\":\"timestamp\"},"
                   "\"rtcTime\":\"%s\",\"rtcValid\":%s,\"dispensingState\":\"%s\","
                   "\"slotFilledMask\":%u,\"currentSlot\":%u,\"previousSlot\":%u,\"targetSlot\":%u,\"wheelAngleDeg\":%u,"
                   "\"positionConfidence\":\"%s\",\"movementInProgress\":%s,\"fsmState\":\"%s\","
                   "\"gateState\":\"%s\",\"busy\":%s,\"lastResult\":\"%s\",\"pillDeliveryVerified\":false,"
                   "\"totalSlots\":%u,\"syncedAlarmCount\":%u,"
                   "\"syncedRevision\":%lu,\"slotsRevision\":%lu,"
                   "\"wifiRssi\":%d,\"localIp\":\"%s\",\"pendingOfflineEvents\":%u}",
                   rtcBuf, (rtcHealthy && rtcTimeAuthoritative) ? "true" : "false", dispensingStatusString(),
                   static_cast<unsigned>(state.slotFilledMask),
                   static_cast<unsigned>(currentSlotNumber()),
                   static_cast<unsigned>(wheelPos.previousSlot),
                   static_cast<unsigned>(wheelPos.targetSlot > 0U ? wheelPos.targetSlot : currentSlotNumber()),
                   static_cast<unsigned>(lroundf(wheelPos.currentAngle)) % 360U,
                   positionConfidenceString(),
                   wheelPos.movementInProgress ? "true" : "false",
                   fsmStateString(),
                   gateCommandedOpen ? "COMMANDED_OPEN" : "COMMANDED_CLOSED",
                   isDispenserBusy() ? "true" : "false",
                   state.lastResult,
                   static_cast<unsigned>(NUM_SLOTS),
                   static_cast<unsigned>(state.alarmCount),
                   static_cast<unsigned long>(state.syncedRevision),
                   static_cast<unsigned long>(state.syncedSlotsRevision),
                   static_cast<int>(WiFi.RSSI()),
                   ipBuf,
                   static_cast<unsigned>(eventCount));
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(jsonBuf)) return false;

  int code = httpsPatchJson(urlBuf, jsonBuf, F("Heartbeat"));
  if (code >= 200 && code < 300) {
    lastHttpCode = code;
    cloudFailCount = 0;
    if (cloudState != CLOUD_OK) {
      Serial.println(F("[CLOUD] Synced with MediKit App! (RTC status = GREEN)"));
    }
    cloudState = CLOUD_OK;
    return true;
  }
  return false;
}

bool pushHistoryEvent(const PendingHistoryEvent& ev) {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/history")) return false;

  char escapedName[42];
  escapeJsonString(ev.medicineName, escapedName, sizeof(escapedName));

  snprintf(jsonBuf, sizeof(jsonBuf),
           "{\"slotNumber\":%u,\"medicineName\":\"%s\","
           "\"scheduledQty\":%u,\"dispensedQty\":%u,\"source\":\"%s\","
           "\"status\":\"%s\",\"dateStr\":\"%s\","
           "\"timestampMs\":{\".sv\":\"timestamp\"}}",
           static_cast<unsigned>(ev.slotNumber), escapedName,
           static_cast<unsigned>(ev.scheduledQty),
           static_cast<unsigned>(ev.dispensedQty),
           ev.source, ev.status, ev.dateStr);

  serviceLanHttp();
  ensureSharedTlsClient();

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(true);
  if (!https.begin(sharedTlsClient, urlBuf)) {
    sharedTlsClient.stop();
    return false;
  }
  https.addHeader(F("Content-Type"), F("application/json"));

  int code = https.POST(reinterpret_cast<uint8_t*>(jsonBuf), strlen(jsonBuf));
  https.end();
  if (code < 200 || code >= 300) {
    sharedTlsClient.stop();
    logCloudError(F("History POST"), code);
    serviceLanHttp();
    yield();
    return false;
  }
  serviceLanHttp();
  yield();

  // Update the exact slot's filled & givenQty node on Firebase immediately
  if (ev.slotNumber >= 1 && ev.slotNumber <= NUM_SLOTS) {
    uint8_t idx = ev.slotNumber - 1U;
    char slotPath[24];
    snprintf(slotPath, sizeof(slotPath), "/slots/slot%u", static_cast<unsigned>(ev.slotNumber));
    if (buildDispenserUrl(urlBuf, sizeof(urlBuf), slotPath)) {
      snprintf(jsonBuf, sizeof(jsonBuf), "{\"filled\":%s,\"givenQty\":%u}",
               state.slots[idx].filled ? "true" : "false",
               static_cast<unsigned>(state.slots[idx].givenQty));
      httpsPatchJson(urlBuf, jsonBuf, F("Slot PATCH"));
    }
  }
  sendTelemetryHeartbeat();
  return true;
}

void markManualCommandStatus(const char* st) {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/manualCommand")) return;
  snprintf(jsonBuf, sizeof(jsonBuf), "{\"status\":\"%s\"}", st ? st : "failed");
  httpsPatchJson(urlBuf, jsonBuf, F("Cmd ACK"));
}

int httpsGetJson(const char* subPath, JsonDocument& doc, const __FlashStringHelper* opName) {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), subPath)) return -101;

  serviceLanHttp();
  ensureSharedTlsClient();

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(true);
  if (!https.begin(sharedTlsClient, urlBuf)) {
    sharedTlsClient.stop();
    logCloudError(opName, -100);
    return -100;
  }

  int code = https.GET();
  if (code != HTTP_CODE_OK) {
    https.end();
    sharedTlsClient.stop();
    serviceLanHttp();
    yield();
    logCloudError(opName, code);
    return code;
  }

  String payload = https.getString();
  https.end();
  serviceLanHttp();
  yield();

  doc.clear();
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    logCloudError(opName, -200);
    return -200;
  }
  cloudFailCount = 0;
  if (cloudState == CLOUD_ERROR) cloudState = CLOUD_OK;
  return HTTP_CODE_OK;
}

void pullManualCommand() {
  if (!hasEnoughHeapForTls() || !buildDispenserUrl(urlBuf, sizeof(urlBuf), "/manualCommand")) return;

  serviceLanHttp();
  ensureSharedTlsClient();

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(true);
  if (!https.begin(sharedTlsClient, urlBuf)) {
    sharedTlsClient.stop();
    return;
  }

  int code = https.GET();
  if (code != HTTP_CODE_OK) {
    https.end();
    sharedTlsClient.stop();
    serviceLanHttp();
    yield();
    if (code == 401 || code == 403 || code < 0) logCloudError(F("Cmd GET"), code);
    return;
  }

  String payload = https.getString();
  https.end();
  serviceLanHttp();
  yield();

  JsonDocument cmdDoc;
  if (deserializeJson(cmdDoc, payload) || cmdDoc.isNull()) return;
  cloudFailCount = 0;
  if (cloudState == CLOUD_ERROR) cloudState = CLOUD_OK;

  const char* st = cmdDoc["status"] | "";
  const char* reqId = cmdDoc["requestId"] | "";
  uint8_t slotNum = cmdDoc["slotNumber"] | (cmdDoc["medicineId"] | 0);
  uint8_t qty = cmdDoc["quantity"] | 1;
  if (strcmp(st, "pending") == 0 && strlen(reqId) > 0 &&
      strcmp(reqId, lastManualCmdId) != 0 && slotNum >= 1 && slotNum <= NUM_SLOTS) {
    snprintf(lastManualCmdId, sizeof(lastManualCmdId), "%s", reqId);
    snprintf(state.lastCmdReqId, sizeof(state.lastCmdReqId), "%s", reqId);
    saveState();
    // Never start the motor and immediately run a blocking HTTPS PATCH here:
    // enqueue the job for updateDispenseFSM() and queue the ACK for the next
    // safe network window.
    bool ok = enqueueSlotDispense(slotNum, qty, "manual_app", true, reqId, true);
    if (!ok) {
      snprintf(pendingManualAckStatus, sizeof(pendingManualAckStatus), "%s",
               (dispenseState == DispenseState::POSITION_UNKNOWN_STATE) ? "position_unknown" : "failed");
      hasPendingManualAck = true;
    } else {
      snprintf(pendingManualAckStatus, sizeof(pendingManualAckStatus), "accepted");
      hasPendingManualAck = true;
    }
  }
}

void pullCloudConfig(bool includeTimeSync) {
  bool changed = false;

  // 1. Timezone-aware DS3231 RTC auto-sync (checked every 60s or on boot/forceSync)
  JsonDocument numDoc;
  if (includeTimeSync) {
    if (httpsGetJson("/tzOffsetSec", numDoc, F("TZ GET")) == HTTP_CODE_OK && !numDoc.isNull()) {
      int32_t cloudTz = numDoc.as<int32_t>();
      if (cloudTz >= -50400 && cloudTz <= 50400 && cloudTz != state.tzOffsetSec) {
        state.tzOffsetSec = cloudTz;
        changed = true;
      }
    }
    if (httpsGetJson("/rtcSyncEpoch", numDoc, F("RTC GET")) == HTTP_CODE_OK && !numDoc.isNull() && rtcHealthy) {
      uint32_t syncEpochUtc = numDoc.as<uint32_t>();
      if (syncEpochUtc > 1700000000UL && syncEpochUtc != lastAppliedRtcSyncEpoch) {
        lastAppliedRtcSyncEpoch = syncEpochUtc;
        uint32_t targetLocalEpoch = static_cast<uint32_t>(static_cast<int64_t>(syncEpochUtc) + state.tzOffsetSec);
        uint32_t localEpoch = rtcUnixTime;
        uint32_t diff = (targetLocalEpoch > localEpoch) ? (targetLocalEpoch - localEpoch) : (localEpoch - targetLocalEpoch);
        if (diff > 60UL) {
          setRtcDateTime(DateTime(targetLocalEpoch));
          Serial.println(F("[RTC] Auto-synced local clock from MediKit App."));
        }
      }
    }
  }

  // 2. Sync custom 8-slot map ONLY when slotsRevision changes (alternating ticks unless forced)
  bool checkSlotsNow = includeTimeSync || !cloudRevCheckToggle;
  bool checkAlarmsNow = includeTimeSync || cloudRevCheckToggle;
  cloudRevCheckToggle = !cloudRevCheckToggle;

  if (checkSlotsNow && !isDispenserBusy()) {
    uint32_t cloudSlotsRev = 0UL;
    if (httpsGetJson("/slotsRevision", numDoc, F("SlotsRev")) == HTTP_CODE_OK && !numDoc.isNull()) {
      cloudSlotsRev = numDoc.as<uint32_t>();
    }
    if (cloudSlotsRev > 0UL && cloudSlotsRev != state.syncedSlotsRevision &&
        eventCount == 0 && jobCount == 0 && !isDispenserBusy()) {
      JsonDocument slotsDoc;
      if (httpsGetJson("/slots", slotsDoc, F("Slots GET")) == HTTP_CODE_OK && slotsDoc.is<JsonObject>()) {
        for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
          char key[10];
          snprintf(key, sizeof(key), "slot%u", static_cast<unsigned>(i + 1U));
          JsonObject so = slotsDoc[key];
          if (so.isNull()) continue;

          const char* nm = so["name"] | state.slots[i].name;
          const char* ds = so["dosage"] | state.slots[i].dosage;
          uint16_t gq = so["givenQty"] | state.slots[i].givenQty;

          if (strncmp(state.slots[i].name, nm, sizeof(SlotData::name)) != 0) {
            snprintf(state.slots[i].name, sizeof(SlotData::name), "%s", nm);
            changed = true;
          }
          if (strncmp(state.slots[i].dosage, ds, sizeof(SlotData::dosage)) != 0) {
            snprintf(state.slots[i].dosage, sizeof(SlotData::dosage), "%s", ds);
            changed = true;
          }
          if (gq > state.slots[i].givenQty) {
            state.slots[i].givenQty = gq;
            changed = true;
          }
          if (!so["filled"].isNull()) {
            uint8_t cf = so["filled"].as<bool>() ? 1U : 0U;
            if (state.slots[i].filled != cf) {
              state.slots[i].filled = cf;
              changed = true;
            }
          }
        }
        state.syncedSlotsRevision = cloudSlotsRev;
        changed = true;
      }
    }
  }

  // 3. Sync alarms ONLY when alarmsRevision changes
  if (checkAlarmsNow && !isDispenserBusy()) {
    uint32_t cloudRev = 0UL;
    if (httpsGetJson("/alarmsRevision", numDoc, F("AlmRev")) == HTTP_CODE_OK && !numDoc.isNull()) {
      cloudRev = numDoc.as<uint32_t>();
    }
    if (cloudRev > 0UL && cloudRev != state.syncedRevision) {
      JsonDocument alarmsDoc;
      if (httpsGetJson("/alarms", alarmsDoc, F("Alarms GET")) == HTTP_CODE_OK) {
        memset(parsedAlarmsScratch, 0, sizeof(parsedAlarmsScratch));
        AlarmEntry* parsed = parsedAlarmsScratch;
        uint8_t cnt = 0;

        if (alarmsDoc.is<JsonObject>()) {
          for (JsonPair kv : alarmsDoc.as<JsonObject>()) {
            JsonObject ao = kv.value().as<JsonObject>();
            if (ao.isNull()) continue;
            uint8_t slotNum = ao["slotNumber"] | (ao["medicineId"] | 0);
            if (slotNum < 1 || slotNum > NUM_SLOTS) continue;
            uint8_t qty = ao["quantity"] | 1;
            if (qty < 1) qty = 1;
            if (qty > NUM_SLOTS) qty = NUM_SLOTS;
            uint8_t en = (ao["enabled"] | true) ? 1 : 0;

            for (JsonVariant tv : ao["times"].as<JsonArray>()) {
              if (cnt >= MAX_ALARMS) break;
              const char* ts = tv.as<const char*>();
              unsigned int hh = 0, mm = 0;
              if (!ts || sscanf(ts, "%u:%u", &hh, &mm) != 2 || hh >= 24U || mm >= 60U) continue;
              AlarmEntry& dst = parsed[cnt++];
              snprintf(dst.alarmKey, sizeof(dst.alarmKey), "%.16s_%02u%02u", kv.key().c_str(), hh, mm);
              dst.slotNumber = slotNum;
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
        state.syncedRevision = cloudRev;
        changed = true;
      }
    }
  }

  if (changed) {
    saveState();
    lastCloudHeartbeatMs = 0; // Push updated alarm/slot revision ACK immediately
    Serial.print(F("[SYNC] EEPROM updated: loaded="));
    Serial.print(countFilledSlots());
    Serial.print(F("/8, alarms="));
    Serial.print(state.alarmCount);
    Serial.print(F(", slotsRev="));
    Serial.print(state.syncedSlotsRevision);
    Serial.print(F(", almRev="));
    Serial.println(state.syncedRevision);
  }
}

void tryAutoPairFromCloud() {
  if (!hasEnoughHeapForTls()) return;
  int n = 0;
  if (strlen(FIREBASE_DB_AUTH) > 0) {
    n = snprintf(urlBuf, sizeof(urlBuf), "%s/pairing/%s.json?auth=%s",
                 FIREBASE_RTDB_URL, DEVICE_ID, FIREBASE_DB_AUTH);
  } else {
    n = snprintf(urlBuf, sizeof(urlBuf), "%s/pairing/%s.json",
                 FIREBASE_RTDB_URL, DEVICE_ID);
  }
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(urlBuf)) return;

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 512);
  client.setTimeout(HTTPS_TIMEOUT_MS);

  HTTPClient https;
  https.setTimeout(HTTPS_TIMEOUT_MS);
  https.setReuse(false);
  if (!https.begin(client, urlBuf)) return;

  int code = https.GET();
  if (code != HTTP_CODE_OK) {
    https.end();
    client.stop();
    yield();
    if (code == 401 || code == 403) logCloudError(F("Auto-Pair"), code);
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, https.getStream());
  https.end();
  client.stop();
  yield();
  if (err || doc.isNull()) return;

  const char* k = doc["apiKey"] | "";
  if (strncmp(k, "SMD-", 4) == 0 && strlen(k) >= 6U && strlen(k) < sizeof(state.apiKey)) {
    snprintf(state.apiKey, sizeof(state.apiKey), "%s", k);
    saveState();
    apiKeyRevoked = false;
    lastKeyVerifyMs = 0;
    cloudState = CLOUD_SYNCING;
    forceCloudSync = true;
    Serial.print(F("[PAIR] Auto-paired API key from MediKit App: "));
    Serial.println(state.apiKey);
  }
}

void startLocalHttpServer() {
  if (localServerStarted) return;
  localServer.on("/status", HTTP_GET, []() {
    char stBuf[320];
    snprintf(stBuf, sizeof(stBuf),
             "{\"ok\":true,\"currentSlot\":%u,\"previousSlot\":%u,\"targetSlot\":%u,"
             "\"wheelAngleDeg\":%u,\"dispensingState\":\"%s\",\"slotFilledMask\":%u,"
             "\"positionConfidence\":\"%s\",\"movementInProgress\":%s,\"fsmState\":\"%s\","
             "\"gateState\":\"%s\",\"busy\":%s,\"lastResult\":\"%s\"}",
             static_cast<unsigned>(currentSlotNumber()),
             static_cast<unsigned>(wheelPos.previousSlot),
             static_cast<unsigned>(wheelPos.targetSlot > 0U ? wheelPos.targetSlot : currentSlotNumber()),
             static_cast<unsigned>(lroundf(wheelPos.currentAngle)) % 360U,
             dispensingStatusString(),
             static_cast<unsigned>(state.slotFilledMask),
             positionConfidenceString(),
             wheelPos.movementInProgress ? "true" : "false",
             fsmStateString(),
             gateCommandedOpen ? "COMMANDED_OPEN" : "COMMANDED_CLOSED",
             isDispenserBusy() ? "true" : "false",
             state.lastResult);
    localServer.send(200, "application/json", stBuf);
  });
  localServer.on("/drop", HTTP_GET, []() {
    String keyArg = localServer.arg("key");
    if (isFirebaseReady() && keyArg.length() > 0 && keyArg != activeApiKey()) {
      localServer.send(403, "application/json", "{\"ok\":false,\"err\":\"bad_key\"}");
      return;
    }
    int slotNum = localServer.arg("slot").toInt();
    int qty = localServer.hasArg("qty") ? localServer.arg("qty").toInt() : 1;
    String reqId = localServer.arg("reqId");
    if (slotNum < 1 || slotNum > NUM_SLOTS) {
      localServer.send(400, "application/json", "{\"ok\":false,\"err\":\"bad_slot\"}");
      return;
    }
    if (reqId.length() > 0 && reqId == lastManualCmdId) {
      localServer.send(200, "application/json", "{\"ok\":true,\"dup\":true}");
      return;
    }
    if (isDispenserBusy() && jobCount >= MAX_SLOT_JOBS) {
      localServer.send(409, "application/json", "{\"ok\":false,\"err\":\"busy\"}");
      return;
    }
    if (reqId.length() > 0) {
      snprintf(lastManualCmdId, sizeof(lastManualCmdId), "%s", reqId.c_str());
      snprintf(state.lastCmdReqId, sizeof(state.lastCmdReqId), "%s", reqId.c_str());
    }
    // Enqueue only — never block inside the HTTP callback or start the motor
    // before returning the HTTP response.
    bool ok = enqueueSlotDispense(static_cast<uint8_t>(slotNum), static_cast<uint8_t>(qty), "manual_app", true, reqId.c_str(), false);
    localServer.send(ok ? 200 : 409, "application/json", ok ? "{\"ok\":true,\"status\":\"accepted\"}" : "{\"ok\":false,\"err\":\"rejected\"}");
  });
  localServer.begin();
  localServerStarted = true;
  Serial.println(F("[LAN] Instant local drop HTTP server ready on port 80."));
}

void updateCloudTelemetry() {
  if (!wifiConfigured) return;

  bool connected = (WiFi.status() == WL_CONNECTED);
  if (connected && !wifiWasConnected) {
    wifiWasConnected = true;
    forceCloudSync = true;
    Serial.print(F("[WIFI] Connected! IP: "));
    Serial.println(WiFi.localIP());
    startLocalHttpServer();
    if (!isFirebaseReady()) {
      cloudState = CLOUD_NO_KEY;
    } else {
      cloudState = CLOUD_SYNCING;
    }
  } else if (!connected && wifiWasConnected) {
    wifiWasConnected = false;
    cloudState = CLOUD_WAIT_WIFI;
    Serial.println(F("[WIFI] Offline — DS3231 RTC & EEPROM alarms remain active."));
  }

  if (connected && localServerStarted) {
    localServer.handleClient();
  }

  if (!connected) return;
  if (!isFirebaseReady()) {
    cloudState = CLOUD_NO_KEY;
    unsigned long nowMs = millis();
    if (lastAutoPairMs == 0 || (nowMs - lastAutoPairMs >= AUTO_PAIR_INTERVAL_MS)) {
      lastAutoPairMs = nowMs;
      tryAutoPairFromCloud();
    }
    return;
  }
  if (!mechanicalNetworkWindowAvailable()) return;

  unsigned long nowMs = millis();

  // 0. Flush any pending manualCommand status ACK in a safe network window
  if (!apiKeyRevoked && hasPendingManualAck) {
    hasPendingManualAck = false;
    markManualCommandStatus(pendingManualAckStatus);
    if (!mechanicalNetworkWindowAvailable()) return;
  }

  // 1. Flush pending drop history events first so App updates instantly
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

  // 2. Fast /manualCommand polling (600ms) + fast alarm/slot revision check (2s) + steady heartbeat (10s)
  if (forceCloudSync || (nowMs - lastCloudSyncMs >= FIREBASE_SYNC_INTERVAL_MS)) {
    bool doKeyCheck = forceCloudSync || (lastKeyVerifyMs == 0) ||
                      (nowMs - lastKeyVerifyMs >= APIKEY_VERIFY_INTERVAL_MS);
    bool doRevCheck = forceCloudSync || (lastRevCheckMs == 0) ||
                      (nowMs - lastRevCheckMs >= REV_CHECK_INTERVAL_MS);
    bool doTimeSync = forceCloudSync || (lastTimeSyncMs == 0) ||
                      (nowMs - lastTimeSyncMs >= TIME_SYNC_INTERVAL_MS);
    bool doHeartbeat = forceCloudSync || (lastCloudHeartbeatMs == 0) ||
                       (nowMs - lastCloudHeartbeatMs >= CLOUD_HEARTBEAT_INTERVAL_MS);
    forceCloudSync = false;
    lastCloudSyncMs = nowMs;

    if (doKeyCheck) {
      lastKeyVerifyMs = nowMs;
      if (!verifyApiKeyActive()) return;
    }
    if (apiKeyRevoked) return;

    // Always check instant drop command first (lowest possible latency)
    pullManualCommand();

    // Check alarm/slot revisions every 2s so new alarms sync into EEPROM almost instantly
    if (doRevCheck && !isDispenserBusy()) {
      lastRevCheckMs = millis();
      if (doTimeSync) lastTimeSyncMs = lastRevCheckMs;
      pullCloudConfig(doTimeSync);
    }

    if ((doHeartbeat || lastCloudHeartbeatMs == 0) && !isDispenserBusy()) {
      lastCloudHeartbeatMs = millis();
      sendTelemetryHeartbeat();
    }
  }
}

// =============================================================================
// 10. SERIAL MONITOR CLI & HEARTBEAT (115200 baud)
// =============================================================================
void printHelp() {
  Serial.println(F("\n--- MediKit 8-Slot Dual-Servo Serial CLI ---"));
  Serial.println(F("  HELP                        Show commands"));
  Serial.println(F("  STATUS                      Show RTC, Wi-Fi, Cloud, 8 slots & heap"));
  Serial.println(F("  QUIET                       Toggle 10s Serial alive heartbeat"));
  Serial.println(F("  APIKEY <SMD-...>            Save permanent API key in EEPROM"));
  Serial.println(F("  DROP <1..8> [1..8]          Dispense Slot 1..8 (matches name for qty>1)"));
  Serial.println(F("  SLOT <1..8>                 Move 360° wheel to Slot & cycle 180° gate"));
  Serial.println(F("  GOTO <1..8>                 Test-rotate 360° wheel to Slot (gate stays CLOSED)"));
  Serial.println(F("  ANGLES                      Print current slot angle, 8 slot angles & timing"));
  Serial.println(F("  TEACH <1..8>                Save manually aligned wheel position as this slot"));
  Serial.println(F("  SETPOS <1..8>               Alias for TEACH <1..8>"));
  Serial.println(F("  ANGLEDEFAULTS               Restore standard 0,45,...315° slot angles"));
  Serial.println(F("  GATE OPEN | GATE CLOSE      Manually test 180° lid/slot gate servo"));
  Serial.println(F("  TESTPIN <5|6|7>             Pulse servo on D5, D6, or D7 to verify wiring"));
  Serial.println(F("  LOAD <1..8> <0|1>           Mark Slot 1..8 Empty (0) or Loaded (1)"));
  Serial.println(F("  NAME <1..8> <Medicine>      Assign custom medicine name to Slot 1..8"));
  Serial.println(F("  JOG <+/-ms>                 Jog 360° servo (+/-ms) to align Slot 1"));
  Serial.println(F("  TUNE <30..2000>             Save both CW & CCW ms-per-slot (45°)"));
  Serial.println(F("  TUNECW <30..2000>           Save CW-only ms-per-slot (45°)"));
  Serial.println(F("  TUNECCW <30..2000>          Save CCW-only ms-per-slot (45°)"));
  Serial.println(F("  STOPUS <1400..1600>         Tune neutral stop pulse (eliminates creep)"));
  Serial.println(F("  SPEEDUS <cwUs> <ccwUs>      Set slow 360° speed (e.g. SPEEDUS 1320 1680)"));
  Serial.println(F("  STARTUP <0..150>            Set motor spin-up deadband ms (default 40)"));
  Serial.println(F("  SLOTDEG <1..8> <0..359>     Set custom center angle (°) for Slot 1..8"));
  Serial.println(F("  GATEANGLES <closed> <open>  Save 180° gate angles (0..180)"));
#if ENABLE_IR_SLOT_SENSOR
  Serial.println(F("  IR ON | IR OFF              Enable/disable D6 IR compartment marker sensor"));
  Serial.println(F("  IRPOL LOW | IRPOL HIGH      Set IR trigger polarity (LOW or HIGH)"));
  Serial.println(F("  IRTEST                      Read live D6 IR sensor state"));
#endif
  Serial.println(F("  HOME                        Set current wheel position as Slot 1 (0°)"));
  Serial.println(F("  SETPOS <1..8>               Confirm physical Slot (1..8) alignment"));
  Serial.println(F("  CLEARFAULT                  Clear FAULT/OUTCOME_UNKNOWN after inspection"));
  Serial.println(F("  DIR                         Flip CW/CCW direction of 360° wheel"));
  Serial.println(F("  SYNC                        Force immediate Firebase App sync now"));
  Serial.println(F("  RESET                       Clear today's alarm trigger flags"));
  Serial.println(F("  FACTORY                     Restore default 8-slot EEPROM settings"));
  Serial.println(F("  SET YYYY-MM-DD HH:MM:SS     Set DS3231 RTC local date & time"));
  Serial.println(F("--------------------------------------------\n"));
}

void printCloudLabel() {
  switch (cloudState) {
    case CLOUD_NO_KEY:    Serial.print(F("NO_KEY")); break;
    case CLOUD_WAIT_WIFI: Serial.print(F("WAIT_WIFI")); break;
    case CLOUD_SYNCING:   Serial.print(F("SYNCING")); break;
    case CLOUD_OK:        Serial.print(F("OK")); break;
    case CLOUD_REVOKED:   Serial.print(F("REVOKED")); break;
    default:
      Serial.print(F("ERR("));
      Serial.print(lastHttpCode);
      Serial.print(')');
      break;
  }
}

void printStatus() {
  Serial.println(F("\n=== MediKit 8-Slot Smart Dispenser Status ==="));
  Serial.println(F("Hardware  : NodeMCU ESP8266 + 360° Wheel (D5) + IR (D6) + 180° Gate (D7) + DS3231"));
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

  Serial.print(F("Cloud     : "));
  printCloudLabel();
  Serial.print(F("  |  API Key: "));
  Serial.println(activeApiKey());

  Serial.print(F("Slot/Angle: Slot "));
  Serial.print(wheelPos.currentSlot);
  Serial.print(F("/8 @ "));
  Serial.print(wheelPos.currentAngle, 1);
  Serial.print(F("° (Prev=S"));
  Serial.print(wheelPos.previousSlot);
  Serial.print(F(", Target=S"));
  Serial.print(wheelPos.targetSlot > 0U ? wheelPos.targetSlot : wheelPos.currentSlot);
  Serial.print(F(", Conf="));
  Serial.print(positionConfidenceString());
  Serial.println(')');
  Serial.print(F("FSM/Gate  : "));
  Serial.print(fsmStateString());
  Serial.print(F(" | MoveInProg="));
  Serial.print(wheelPos.movementInProgress ? F("YES") : F("NO"));
  Serial.print(F(" | Gate="));
  Serial.print(gateCommandedOpen ? F("COMMANDED_OPEN") : F("COMMANDED_CLOSED"));
  Serial.print(F(" | LastResult="));
  Serial.println(state.lastResult);
  Serial.print(F("Calib     : CW="));
  Serial.print(state.servoCwMsPerSlot);
  Serial.print(F("ms CCW="));
  Serial.print(state.servoCcwMsPerSlot);
  Serial.print(F("ms Stop="));
  Serial.print(state.servoStopUs);
  Serial.print(F("us CW="));
  Serial.print(state.servoCwUs);
  Serial.print(F("us CCW="));
  Serial.print(state.servoCcwUs);
  Serial.print(F("us Startup="));
  Serial.print(state.rotorStartupMs);
  Serial.println(F("ms"));
  Serial.print(F("Mask/Alms : 0x"));
  Serial.print(state.slotFilledMask, HEX);
  Serial.print(F("  |  Loaded="));
  Serial.print(countFilledSlots());
  Serial.print(F("/8  |  Alarms="));
  Serial.println(state.alarmCount);

  for (uint8_t i = 0; i < NUM_SLOTS; ++i) {
    char ln[88];
    snprintf(ln, sizeof(ln), "  [S%u] %-18s %-8s  %s  Given=%u",
             static_cast<unsigned>(i + 1U),
             slotDisplayName(i),
             state.slots[i].dosage,
             state.slots[i].filled ? "LOADED" : "EMPTY ",
             static_cast<unsigned>(state.slots[i].givenQty));
    Serial.println(ln);
  }
  Serial.println(F("=============================================\n"));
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
  Serial.print(F(" | Cloud="));
  printCloudLabel();
  Serial.print(F(" | Slot="));
  Serial.print(currentSlotNumber());
  Serial.print(F("/8 | Heap="));
  Serial.print(ESP.getFreeHeap() / 1024UL);
  Serial.println(F("KB"));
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
#if ENABLE_IR_SLOT_SENSOR
  } else if (strcasecmp(cmd, "IR ON") == 0) {
    state.irEnabled = 1;
    saveState();
    Serial.println(F("[IR] Closed-loop D6 marker counting ENABLED."));
  } else if (strcasecmp(cmd, "IR OFF") == 0) {
    state.irEnabled = 0;
    saveState();
    Serial.println(F("[IR] Closed-loop marker counting DISABLED (timed mode)."));
  } else if (strcasecmp(cmd, "IRPOL LOW") == 0) {
    state.irActiveLow = 1;
    saveState();
    Serial.println(F("[IR] Polarity set to ACTIVE LOW (marker = LOW)."));
  } else if (strcasecmp(cmd, "IRPOL HIGH") == 0) {
    state.irActiveLow = 0;
    saveState();
    Serial.println(F("[IR] Polarity set to ACTIVE HIGH (marker = HIGH)."));
  } else if (strcasecmp(cmd, "IRTEST") == 0) {
    int raw = digitalRead(PIN_IR_SLOT_SENSOR);
    Serial.print(F("[IR] D6 raw="));
    Serial.print(raw ? F("HIGH") : F("LOW"));
    Serial.print(F(" | Mode="));
    Serial.print(state.irEnabled ? F("ON") : F("OFF"));
    Serial.print(F(" | Trigger="));
    Serial.print(state.irActiveLow ? F("LOW") : F("HIGH"));
    Serial.print(F(" -> "));
    Serial.println(readIrDetected() ? F("MARKER DETECTED") : F("CLEAR"));
#endif
  } else if (strcasecmp(cmd, "HOME") == 0) {
    teachWheelPosition(0U);
  } else if ((strncasecmp(cmd, "TEACH", 5) == 0 && (cmd[5] == ' ' || cmd[5] == '\t')) ||
             (strncasecmp(cmd, "SETPOS", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t'))) {
    const char* arg = (strncasecmp(cmd, "TEACH", 5) == 0) ? cmd + 6 : cmd + 7;
    int s = atoi(arg);
    if (s >= 1 && s <= NUM_SLOTS) {
      teachWheelPosition(static_cast<uint8_t>(s - 1));
    } else {
      Serial.println(F("[CMD] Usage: TEACH <1..8>"));
    }
  } else if (strcasecmp(cmd, "ANGLEDEFAULTS") == 0) {
    restoreStandardSlotAngles();
  /* Legacy SETPOS handling is included in the TEACH branch above. */
  } else if (strncasecmp(cmd, "SETPOS", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t')) {
    int s = atoi(cmd + 7);
    if (s >= 1 && s <= NUM_SLOTS) {
      teachWheelPosition(static_cast<uint8_t>(s - 1));
    } else {
      Serial.println(F("[CMD] Usage: SETPOS <1..8>"));
    }
  } else if (strcasecmp(cmd, "CLEARFAULT") == 0) {
    if (isMechanicalActive()) {
      Serial.println(F("[CMD] Busy — wait for active cycle."));
    } else if (wheelPos.confidence == POSITION_UNKNOWN) {
      Serial.println(F("[SAFETY] Position is UNKNOWN — run HOME or SETPOS <1..8> to reconcile."));
    } else {
      parkWheelStoppedSafe();
      parkGateClosedOnBoot();
      state.moveInProgress = 0U;
      state.gateInProgress = 0U;
      snprintf(state.lastResult, sizeof(state.lastResult), "FAULT_CLEARED");
      saveState();
      dispenseState = DispenseState::IDLE;
      forceCloudSync = true;
      Serial.println(F("[SAFETY] Fault cleared — FSM returned to IDLE."));
    }
  } else if (strcasecmp(cmd, "DIR") == 0) {
    rotorInvertDir = !rotorInvertDir;
    state.rotorInvertDir = rotorInvertDir ? 1U : 0U;
    saveState();
    Serial.print(F("[ROTOR-360] Wheel direction inverted (saved) = "));
    Serial.println(rotorInvertDir ? F("ON (reversed CW/CCW)") : F("OFF (normal CW/CCW)"));
  } else if (strcasecmp(cmd, "SYNC") == 0) {
    forceCloudSync = true;
    lastKeyVerifyMs = 0;
    apiKeyRevoked = false;
    Serial.println(F("[CMD] Real-time Firebase sync queued."));
  } else if (strcasecmp(cmd, "RESET") == 0) {
    state.triggeredMask = 0;
    saveState();
    Serial.println(F("[EEPROM] Cleared today's trigger flags."));
  } else if (strcasecmp(cmd, "FACTORY") == 0) {
    initDefaultState();
    Serial.println(F("[EEPROM] Restored default 8-slot settings."));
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
      lastKeyVerifyMs = 0;
      cloudState = (WiFi.status() == WL_CONNECTED) ? CLOUD_SYNCING : CLOUD_WAIT_WIFI;
      forceCloudSync = true;
      Serial.print(F("[EEPROM] API key saved: "));
      Serial.println(state.apiKey);
      Serial.println(F("[CLOUD] Connecting to MediKit App now..."));
    } else {
      Serial.println(F("[CMD] Usage: APIKEY SMD-XXXXXXXXXXXXXXXXXXXX"));
    }
  } else if (strncasecmp(cmd, "DROP", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int slot = 0, qty = 1;
    if (sscanf(cmd + 5, "%d %d", &slot, &qty) >= 1 &&
        slot >= 1 && slot <= NUM_SLOTS && qty >= 1 && qty <= NUM_SLOTS) {
      char serReq[32];
      snprintf(serReq, sizeof(serReq), "ser_drop_%lu", millis());
      enqueueSlotDispense(static_cast<uint8_t>(slot), static_cast<uint8_t>(qty), "serial_cmd", true, serReq, false);
    } else {
      Serial.println(F("[CMD] Usage: DROP <1..8> [1..8]"));
    }
  } else if (strncasecmp(cmd, "SLOT", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int s = atoi(cmd + 5);
    if (s >= 1 && s <= NUM_SLOTS) {
      char serReq[32];
      snprintf(serReq, sizeof(serReq), "ser_slot_%lu", millis());
      enqueueSlotDispense(static_cast<uint8_t>(s), 1U, "serial_cmd", true, serReq, false);
    } else {
      Serial.println(F("[CMD] Usage: SLOT <1..8>"));
    }
  } else if (strncasecmp(cmd, "GOTO", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int s = atoi(cmd + 5);
    if (s >= 1 && s <= NUM_SLOTS) {
      moveRotorToSlotTest(static_cast<uint8_t>(s - 1));
    } else {
      Serial.println(F("[CMD] Usage: GOTO <1..8>"));
    }
  } else if (strcasecmp(cmd, "ANGLES") == 0) {
    printAnglesTable();
  } else if (strncasecmp(cmd, "LOAD", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int slot = 0, val = -1;
    if (sscanf(cmd + 5, "%d %d", &slot, &val) == 2 &&
        slot >= 1 && slot <= NUM_SLOTS && (val == 0 || val == 1)) {
      state.slots[slot - 1].filled = static_cast<uint8_t>(val);
      saveState();
      forceCloudSync = true;
      printStatus();
    } else {
      Serial.println(F("[CMD] Usage: LOAD <1..8> <0|1>"));
    }
  } else if (strncasecmp(cmd, "NAME", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    char* p = cmd + 5;
    while (*p == ' ' || *p == '\t') ++p;
    int slot = atoi(p);
    while (*p >= '0' && *p <= '9') ++p;
    while (*p == ' ' || *p == '\t') ++p;
    if (slot >= 1 && slot <= NUM_SLOTS) {
      snprintf(state.slots[slot - 1].name, sizeof(SlotData::name), "%s", p);
      saveState();
      forceCloudSync = true;
      Serial.print(F("[EEPROM] Slot "));
      Serial.print(slot);
      Serial.print(F(" renamed to: "));
      Serial.println(slotDisplayName(static_cast<uint8_t>(slot - 1)));
    } else {
      Serial.println(F("[CMD] Usage: NAME <1..8> <MedicineName>"));
    }
  } else if (strncasecmp(cmd, "TESTPIN", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t')) {
    int d = atoi(cmd + 8);
    uint8_t gpio = (d == 5) ? 14 : (d == 6) ? 12 : (d == 7) ? 13 : 255;
    if (gpio == 255 || isDispenserBusy()) {
      Serial.println(F("[CMD] Usage: TESTPIN <5|6|7> (when idle)"));
    } else {
      Servo testS;
      testS.attach(gpio, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
      testS.writeMicroseconds(state.servoCwUs);
      delay(600);
      testS.writeMicroseconds(state.servoStopUs);
      delay(120);
      testS.detach();
      digitalWrite(gpio, LOW);
      Serial.print(F("[TESTPIN] Pulsed NodeMCU D"));
      Serial.print(d);
      Serial.print(F(" (GPIO "));
      Serial.print(gpio);
      Serial.println(F(") for 600 ms."));
    }
  } else if (strncasecmp(cmd, "JOG", 3) == 0 && (cmd[3] == ' ' || cmd[3] == '\t')) {
    jogRotorMs(static_cast<int32_t>(atol(cmd + 4)));
  } else if (strncasecmp(cmd, "TUNECW", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t')) {
    int ms = atoi(cmd + 7);
    if (ms >= 30 && ms <= 2000) {
      state.servoCwMsPerSlot = static_cast<uint16_t>(ms);
      saveState();
      Serial.print(F("[EEPROM] Saved CW 45° tune = "));
      Serial.print(ms);
      Serial.println(F(" ms/slot"));
    } else {
      Serial.println(F("[CMD] Usage: TUNECW <30..2000>"));
    }
  } else if (strncasecmp(cmd, "TUNECCW", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t')) {
    int ms = atoi(cmd + 8);
    if (ms >= 30 && ms <= 2000) {
      state.servoCcwMsPerSlot = static_cast<uint16_t>(ms);
      saveState();
      Serial.print(F("[EEPROM] Saved CCW 45° tune = "));
      Serial.print(ms);
      Serial.println(F(" ms/slot"));
    } else {
      Serial.println(F("[CMD] Usage: TUNECCW <30..2000>"));
    }
  } else if (strncasecmp(cmd, "STOPUS", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t')) {
    int us = atoi(cmd + 7);
    if (us >= 1400 && us <= 1600) {
      state.servoStopUs = static_cast<uint16_t>(us);
      saveState();
      Serial.print(F("[EEPROM] Saved neutral stop pulse = "));
      Serial.print(us);
      Serial.println(F(" us"));
    } else {
      Serial.println(F("[CMD] Usage: STOPUS <1400..1600>"));
    }
  } else if (strncasecmp(cmd, "SPEEDUS", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t')) {
    int cw = 0, ccw = 0;
    if (sscanf(cmd + 8, "%d %d", &cw, &ccw) == 2 &&
        cw >= 1000 && cw <= 1480 && ccw >= 1520 && ccw <= 2000) {
      state.servoCwUs = static_cast<uint16_t>(cw);
      state.servoCcwUs = static_cast<uint16_t>(ccw);
      saveState();
      Serial.print(F("[EEPROM] Saved 360° speed pulses: CW="));
      Serial.print(cw);
      Serial.print(F(" us, CCW="));
      Serial.print(ccw);
      Serial.println(F(" us"));
    } else {
      Serial.println(F("[CMD] Usage: SPEEDUS <1000..1480> <1520..2000>"));
    }
  } else if (strncasecmp(cmd, "STARTUP", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t')) {
    int ms = atoi(cmd + 8);
    if (ms >= 0 && ms <= 150) {
      state.rotorStartupMs = static_cast<uint16_t>(ms);
      saveState();
      Serial.print(F("[EEPROM] Saved rotor startup deadband = "));
      Serial.print(ms);
      Serial.println(F(" ms"));
    } else {
      Serial.println(F("[CMD] Usage: STARTUP <0..150>"));
    }
  } else if (strncasecmp(cmd, "SLOTDEG", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t')) {
    int slot = 0;
    float deg = -1.0f;
    if (sscanf(cmd + 8, "%d %f", &slot, &deg) == 2 &&
        slot >= 1 && slot <= NUM_SLOTS && deg >= 0.0f && deg < 360.0f) {
      state.slotCenterDeg[slot - 1] = normalizeAngle(deg);
      if (static_cast<uint8_t>(slot - 1) == currentSlotIdx) {
        wheelPos.currentAngle = state.slotCenterDeg[slot - 1];
      }
      saveState();
      Serial.print(F("[EEPROM] Slot "));
      Serial.print(slot);
      Serial.print(F(" center angle = "));
      Serial.print(state.slotCenterDeg[slot - 1], 1);
      Serial.println(F("°"));
    } else {
      Serial.println(F("[CMD] Usage: SLOTDEG <1..8> <0..359.9>"));
    }
  } else if (strncasecmp(cmd, "GATEANGLES", 10) == 0 && (cmd[10] == ' ' || cmd[10] == '\t')) {
    int closedA = -1, openA = -1;
    if (sscanf(cmd + 11, "%d %d", &closedA, &openA) == 2 &&
        closedA >= 0 && closedA <= 180 && openA >= 0 && openA <= 180) {
      state.gateClosedAngle = static_cast<uint8_t>(closedA);
      state.gateOpenAngle = static_cast<uint8_t>(openA);
      saveState();
      Serial.print(F("[EEPROM] Saved 180° gate angles: closed="));
      Serial.print(closedA);
      Serial.print(F("°, open="));
      Serial.print(openA);
      Serial.println(F("°"));
    } else {
      Serial.println(F("[CMD] Usage: GATEANGLES <0..180> <0..180>"));
    }
  } else if (strncasecmp(cmd, "TUNE", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int ms = atoi(cmd + 5);
    if (ms >= 30 && ms <= 2000) {
      state.servoMsPerSlot = static_cast<uint16_t>(ms);
      state.servoCwMsPerSlot = static_cast<uint16_t>(ms);
      state.servoCcwMsPerSlot = static_cast<uint16_t>(ms);
      saveState();
      Serial.print(F("[EEPROM] Saved both CW & CCW 45° tune = "));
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
RF_PRE_INIT() {
  system_phy_set_powerup_option(0);
  system_phy_set_max_tpw(48);
}

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.setDebugOutput(false);
  delay(100);
  Serial.println();
  Serial.println(F("[BOOT] MediKit ESP8266 starting..."));
  Serial.flush();

  blinkStartupLed();

  for (uint8_t i = 0; i < 6; ++i) {
    delay(100);
    yield();
  }

  Serial.println();
  Serial.println(F("================================================="));
  Serial.println(F("MediKit Smart Medicine Dispenser (v3.0 · 8-Slot)"));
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

  Serial.println(F("[BOOT] 3/4 Loading EEPROM 8-Slot State..."));
  Serial.flush();
  loadState();
  parkWheelStoppedSafe();
  parkGateClosedOnBoot();
  yield();

  Serial.println(F("[BOOT] 4/4 Configuring Wi-Fi & Firebase Telemetry..."));
  Serial.flush();
  initWifiAndCloud();
  yield();

  printHelp();
  printStatus();
  Serial.flush();
  lastHeartbeatLogMs = millis();
}

void loop() {
  updateDispenseFSM();
  serviceLanHttp();
  updateStatusLed();
  pollSerial();
  updateRtc();
  updateDispenseFSM();
  updateScheduler();
  updateDispenseFSM();
  if (mechanicalNetworkWindowAvailable()) {
    updateCloudTelemetry();
  }
  serviceLanHttp();
  updateSerialHeartbeat();
  updateDispenseFSM();
  yield();
}
