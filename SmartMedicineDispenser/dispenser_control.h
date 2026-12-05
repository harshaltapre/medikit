#ifndef DISPENSER_CONTROL_H
#define DISPENSER_CONTROL_H

#include <Arduino.h>
#include <Servo.h>
#include "config.h"

/**
 * Non-blocking actuator & sensor controller for the 12-slot PVC rotary wheel:
 *  - Indexes any physical slot (0..11, 30 deg apart) via shortest-path stepping
 *    using either NEMA 17 + A4988 OR 28BYJ-48 + ULN2003 (selected in config.h).
 *  - Keeps SG90 bottom drop-gate shutter strictly CLOSED (0 deg) while rotating
 *    across filled slots, opening (90 deg) only after stopping over target slot.
 *  - Confirms physical pill drop via active-LOW IR sensor (D4) with retry.
 *  - Drives BC547 NPN buzzer stage (D0) non-blockingly.
 */
class DispenserControl {
 public:
  enum DispenseState : uint8_t {
    STATE_IDLE = 0,
    STATE_STEPPING,
    STATE_TRAY_SETTLE,
    STATE_GATE_OPENING,
    STATE_GATE_CLOSING,
    STATE_RETRY_WAIT,
    STATE_DONE
  };

  void begin() {
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

#if USE_ULN2003_28BYJ48
    pinMode(PIN_ULN_IN1, OUTPUT);
    pinMode(PIN_ULN_IN2, OUTPUT);
    pinMode(PIN_ULN_IN3, OUTPUT);
    pinMode(PIN_ULN_IN4, OUTPUT);
    releaseUlnCoils();
#else
    pinMode(PIN_STEPPER_STEP, OUTPUT);
    pinMode(PIN_STEPPER_DIR, OUTPUT);
    digitalWrite(PIN_STEPPER_STEP, LOW);
    digitalWrite(PIN_STEPPER_DIR, LOW);
#endif

    pinMode(PIN_IR_SENSOR, INPUT_PULLUP);
    resetIrDebounce();

    // Always close bottom shutter before any tray motion
    _gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    _gateServo.write(GATE_CLOSED_ANGLE);
    delay(450);
    _gateServo.detach();

    _state = STATE_IDLE;
    _activeSlot = -1;
    _currentStepPos = 0;
    _alarmActive = false;
    _beepActive = false;
  }

  void update() {
    updateIrSensor();
    updateMachine();
    updateBuzzer();
  }

  /**
   * Rotates to physical slotIdx (0..11) and pulses the SG90 shutter to drop its 1 pill.
   */
  bool startDispenseSlot(uint8_t slotIdx) {
    if (slotIdx >= NUM_SLOTS || _state != STATE_IDLE) {
      return false;
    }

    _activeSlot = static_cast<int8_t>(slotIdx);
    _pillDetected = false;
    _attemptCount = 0;
    _dropDetectedMs = 0;
    _lastIrTriggerMs = 0;
    resetIrDebounce();

    // Exact rounded target step for 12 slots (eliminates cumulative drift across 360 deg)
    int32_t targetStep =
        (static_cast<int32_t>(slotIdx) * static_cast<int32_t>(STEPS_PER_REVOLUTION) +
         (NUM_SLOTS / 2)) / NUM_SLOTS;

    int32_t diff = targetStep - _currentStepPos;
    int32_t halfRev = static_cast<int32_t>(STEPS_PER_REVOLUTION) / 2;
    if (diff > halfRev) {
      diff -= STEPS_PER_REVOLUTION;
    } else if (diff < -halfRev) {
      diff += STEPS_PER_REVOLUTION;
    }

    _stepDirPositive = (diff >= 0);
    _stepsRemaining = (diff >= 0) ? diff : -diff;

#if !USE_ULN2003_28BYJ48
    digitalWrite(PIN_STEPPER_DIR, _stepDirPositive ? HIGH : LOW);
#endif

    _lastStepMs = millis();
    _stateTimestamp = _lastStepMs;

    if (_stepsRemaining > 0) {
      _state = STATE_STEPPING;
      Serial.print(F("[STEPPER] Moving "));
      Serial.print(_stepsRemaining);
      Serial.print(F(" steps to physical Slot "));
      Serial.println(slotIdx + 1);
    } else {
      _state = STATE_TRAY_SETTLE;
      Serial.print(F("[STEPPER] Already aligned over Slot "));
      Serial.println(slotIdx + 1);
    }
    return true;
  }

  bool isBusy() const {
    return _state != STATE_IDLE;
  }

  bool isStepping() const {
    return _state == STATE_STEPPING || _state == STATE_TRAY_SETTLE;
  }

  int8_t activeSlot() const {
    return _activeSlot;
  }

  uint8_t currentSlotNumber() const {
    int32_t pos = _currentStepPos % static_cast<int32_t>(STEPS_PER_REVOLUTION);
    if (pos < 0) pos += static_cast<int32_t>(STEPS_PER_REVOLUTION);
    uint8_t idx = static_cast<uint8_t>(
        ((pos * static_cast<int32_t>(NUM_SLOTS)) + (static_cast<int32_t>(STEPS_PER_REVOLUTION) / 2)) /
        static_cast<int32_t>(STEPS_PER_REVOLUTION)) % NUM_SLOTS;
    return idx + 1;
  }

  bool isIrBeamBlocked() const {
    return _irStableBlocked;
  }

  bool consumeSlotResult(uint8_t& slotIdx, bool& pillDropped) {
    if (_state != STATE_DONE || _activeSlot < 0) {
      return false;
    }
    slotIdx = static_cast<uint8_t>(_activeSlot);
    pillDropped = _pillDetected;

    _activeSlot = -1;
    _pillDetected = false;
    _state = STATE_IDLE;
    return true;
  }

  void nudgeStepper(int32_t steps) {
    if (_state != STATE_IDLE || steps == 0) {
      return;
    }
    bool dirPos = (steps > 0);
    int32_t count = dirPos ? steps : -steps;
#if !USE_ULN2003_28BYJ48
    digitalWrite(PIN_STEPPER_DIR, dirPos ? HIGH : LOW);
#endif
    for (int32_t i = 0; i < count; ++i) {
      emitSingleStep(dirPos);
      delay(STEP_INTERVAL_MS);
    }
#if USE_ULN2003_28BYJ48
    releaseUlnCoils();
#endif
  }

  void zeroStepperHome() {
    _currentStepPos = 0;
    Serial.println(F("[STEPPER] Home calibrated: current position = Slot 1 (step 0)."));
  }

  void startAlarm() {
    _beepActive = false;
    _alarmActive = true;
    _buzzerOutputHigh = true;
    _buzzerTimestamp = millis();
    digitalWrite(PIN_BUZZER, HIGH);
  }

  void stopAlarm() {
    _alarmActive = false;
    _beepActive = false;
    _buzzerOutputHigh = false;
    digitalWrite(PIN_BUZZER, LOW);
  }

  bool isAlarmActive() const {
    return _alarmActive;
  }

  void beep(uint16_t durationMs = 80) {
    if (_alarmActive || durationMs == 0) {
      return;
    }
    _beepActive = true;
    _beepDurationMs = durationMs;
    _beepTimestamp = millis();
    _buzzerOutputHigh = true;
    digitalWrite(PIN_BUZZER, HIGH);
  }

 private:
  Servo _gateServo;
  DispenseState _state = STATE_IDLE;
  int8_t _activeSlot = -1;

  int32_t _currentStepPos = 0;
  int32_t _stepsRemaining = 0;
  bool _stepDirPositive = true;
  unsigned long _lastStepMs = 0;

#if USE_ULN2003_28BYJ48
  uint8_t _ulnPhase = 0;
#endif

  bool _pillDetected = false;
  uint8_t _attemptCount = 0;
  unsigned long _dropDetectedMs = 0;
  unsigned long _stateTimestamp = 0;

  bool _irLastRaw = false;
  bool _irStableBlocked = false;
  unsigned long _irLastChangeMs = 0;
  unsigned long _lastIrTriggerMs = 0;

  bool _alarmActive = false;
  bool _buzzerOutputHigh = false;
  unsigned long _buzzerTimestamp = 0;

  bool _beepActive = false;
  uint16_t _beepDurationMs = 0;
  unsigned long _beepTimestamp = 0;

  void emitSingleStep(bool dirPos) {
#if USE_ULN2003_28BYJ48
    static const uint8_t SEQ[4][4] = {
      {1, 1, 0, 0},
      {0, 1, 1, 0},
      {0, 0, 1, 1},
      {1, 0, 0, 1}
    };
    _ulnPhase = dirPos ? ((_ulnPhase + 1) & 0x03) : ((_ulnPhase + 3) & 0x03);
    digitalWrite(PIN_ULN_IN1, SEQ[_ulnPhase][0]);
    digitalWrite(PIN_ULN_IN2, SEQ[_ulnPhase][1]);
    digitalWrite(PIN_ULN_IN3, SEQ[_ulnPhase][2]);
    digitalWrite(PIN_ULN_IN4, SEQ[_ulnPhase][3]);
#else
    (void)dirPos;
    digitalWrite(PIN_STEPPER_STEP, HIGH);
    delayMicroseconds(STEP_PULSE_US);
    digitalWrite(PIN_STEPPER_STEP, LOW);
#endif
  }

#if USE_ULN2003_28BYJ48
  void releaseUlnCoils() {
    digitalWrite(PIN_ULN_IN1, LOW);
    digitalWrite(PIN_ULN_IN2, LOW);
    digitalWrite(PIN_ULN_IN3, LOW);
    digitalWrite(PIN_ULN_IN4, LOW);
  }
#endif

  void resetIrDebounce() {
    bool blocked = (digitalRead(PIN_IR_SENSOR) == IR_ACTIVE_STATE);
    _irLastRaw = blocked;
    _irStableBlocked = blocked;
    _irLastChangeMs = millis();
  }

  void updateIrSensor() {
    bool rawBlocked = (digitalRead(PIN_IR_SENSOR) == IR_ACTIVE_STATE);
    unsigned long nowMs = millis();

    if (rawBlocked != _irLastRaw) {
      _irLastRaw = rawBlocked;
      _irLastChangeMs = nowMs;
    }

    if ((nowMs - _irLastChangeMs) >= IR_DEBOUNCE_MS && rawBlocked != _irStableBlocked) {
      _irStableBlocked = rawBlocked;
      if (_irStableBlocked &&
          (_state == STATE_GATE_OPENING || _state == STATE_GATE_CLOSING)) {
        if (_lastIrTriggerMs == 0 || (nowMs - _lastIrTriggerMs) >= IR_RETRIGGER_MS) {
          _pillDetected = true;
          _lastIrTriggerMs = nowMs;
          if (_dropDetectedMs == 0) {
            _dropDetectedMs = nowMs;
          }
          Serial.print(F("[IR] Pill drop verified from Slot "));
          Serial.println(_activeSlot + 1);
        }
      }
    }
  }

  void openGateAttempt() {
    _dropDetectedMs = 0;
    ++_attemptCount;
    _gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    _gateServo.write(GATE_OPEN_ANGLE);
    _stateTimestamp = millis();
    _state = STATE_GATE_OPENING;

    Serial.print(F("[GATE] Opening shutter for Slot "));
    Serial.print(_activeSlot + 1);
    Serial.print(F(" (attempt "));
    Serial.print(_attemptCount);
    Serial.println(')');
  }

  void updateMachine() {
    if (_activeSlot < 0 || _activeSlot >= NUM_SLOTS) {
      return;
    }
    unsigned long nowMs = millis();

    switch (_state) {
      case STATE_IDLE:
      case STATE_DONE:
        break;

      case STATE_STEPPING:
        if (_stepsRemaining <= 0) {
#if USE_ULN2003_28BYJ48
          releaseUlnCoils();
#endif
          _stateTimestamp = nowMs;
          _state = STATE_TRAY_SETTLE;
          break;
        }
        if (nowMs - _lastStepMs >= STEP_INTERVAL_MS) {
          _lastStepMs = nowMs;
          emitSingleStep(_stepDirPositive);
          --_stepsRemaining;
          if (_stepDirPositive) {
            _currentStepPos = (_currentStepPos + 1) % STEPS_PER_REVOLUTION;
          } else {
            _currentStepPos = (_currentStepPos - 1 + STEPS_PER_REVOLUTION) % STEPS_PER_REVOLUTION;
          }
          if (_stepsRemaining == 0) {
#if USE_ULN2003_28BYJ48
            releaseUlnCoils();
#endif
            _stateTimestamp = nowMs;
            _state = STATE_TRAY_SETTLE;
          }
        }
        break;

      case STATE_TRAY_SETTLE:
        if (nowMs - _stateTimestamp >= STEPPER_SETTLE_MS) {
          openGateAttempt();
        }
        break;

      case STATE_GATE_OPENING: {
        bool earlyClose = _pillDetected &&
                          (nowMs - _dropDetectedMs >= GATE_EARLY_CLOSE_DELAY_MS);
        bool timedOut = (nowMs - _stateTimestamp >= GATE_OPEN_DURATION_MS);
        if (earlyClose || timedOut) {
          _gateServo.write(GATE_CLOSED_ANGLE);
          _stateTimestamp = nowMs;
          _state = STATE_GATE_CLOSING;
        }
        break;
      }

      case STATE_GATE_CLOSING:
        if (nowMs - _stateTimestamp >= SERVO_SETTLE_DURATION_MS) {
          _gateServo.detach();
          if (_pillDetected || _attemptCount >= MAX_ATTEMPTS_PER_SLOT) {
            _state = STATE_DONE;
          } else {
            _stateTimestamp = nowMs;
            _state = STATE_RETRY_WAIT;
          }
        }
        break;

      case STATE_RETRY_WAIT:
        if (nowMs - _stateTimestamp >= RETRY_PAUSE_MS) {
          openGateAttempt();
        }
        break;
    }
  }

  void updateBuzzer() {
    unsigned long nowMs = millis();
    if (_alarmActive) {
      unsigned long interval = _buzzerOutputHigh ? BUZZER_ON_MS : BUZZER_OFF_MS;
      if (nowMs - _buzzerTimestamp >= interval) {
        _buzzerOutputHigh = !_buzzerOutputHigh;
        _buzzerTimestamp = nowMs;
        digitalWrite(PIN_BUZZER, _buzzerOutputHigh ? HIGH : LOW);
      }
      return;
    }
    if (_beepActive && (nowMs - _beepTimestamp >= _beepDurationMs)) {
      _beepActive = false;
      _buzzerOutputHigh = false;
      digitalWrite(PIN_BUZZER, LOW);
    }
  }
};

#endif  // DISPENSER_CONTROL_H
