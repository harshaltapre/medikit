#ifndef DISPENSER_CONTROL_H
#define DISPENSER_CONTROL_H

#include <Arduino.h>
#include <Servo.h>
#include "config.h"

/**
 * Non-blocking dual-servo electromechanical controller optimized for 3.7V Li-ion + TP4056 power:
 *  - Servo 1 (360° Continuous Rotation on D5): Shortest-path bidirectional compartment indexing
 *    across Slots 1..12 (30° per slot). Automatically detaches after neutral brake so the 360°
 *    servo never creeps or drains the rechargeable battery cell while idle.
 *  - Servo 2 (180° Positional on D7): Slot drop gate kept strictly CLOSED (0°) during rotation,
 *    opened (GATE_OPEN_ANGLE) over the target compartment, then closed and detached.
 */
class DispenserControl {
 public:
  void begin(uint16_t initialMsPerSlot = DEFAULT_360_MS_PER_SLOT) {
    _msPerSlot = (initialMsPerSlot >= 30U && initialMsPerSlot <= 2000U)
                     ? initialMsPerSlot
                     : DEFAULT_360_MS_PER_SLOT;

    // Ensure 360° rotor servo is idle and 180° slot gate starts strictly CLOSED (0°)
    _rotorServo.detach();

    _gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    _gateServo.write(GATE_CLOSED_ANGLE);
    delay(350);
    _gateServo.detach();

    _currentSlotIdx = 0; // Boot home = Slot 1 (index 0)
    _activeSlot = -1;
    _state = STATE_IDLE;
  }

  void setMsPerSlot(uint16_t ms) {
    if (ms >= 30U && ms <= 2000U) {
      _msPerSlot = ms;
    }
  }

  uint16_t msPerSlot() const {
    return _msPerSlot;
  }

  void update() {
    if (_state == STATE_IDLE || _state == STATE_DONE) {
      return;
    }

    unsigned long nowMs = millis();

    switch (_state) {
      case STATE_ROTATING:
        if (nowMs - _stateTimestamp >= _rotationDurationMs) {
          // Apply active neutral stop pulse before detaching 360° continuous servo
          _rotorServo.writeMicroseconds(SERVO_360_STOP_US);
          _currentSlotIdx = static_cast<uint8_t>(_activeSlot);
          _state = STATE_ROTOR_BRAKE;
          _stateTimestamp = nowMs;
        }
        break;

      case STATE_ROTOR_BRAKE:
        if (nowMs - _stateTimestamp >= ROTOR_BRAKE_MS) {
          _rotorServo.detach(); // Zero creep & zero idle Li-ion battery drain
          _state = STATE_ROTOR_SETTLE;
          _stateTimestamp = nowMs;
        }
        break;

      case STATE_ROTOR_SETTLE:
        if (nowMs - _stateTimestamp >= ROTOR_SETTLE_MS) {
          // Target compartment settled over drop chute -> open 180° gate servo
          _gateServo.attach(PIN_SERVO_GATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
          _gateServo.write(GATE_OPEN_ANGLE);
          _state = STATE_GATE_OPEN;
          _stateTimestamp = nowMs;
          Serial.print(F("[GATE-180] Opened slot gate over Slot "));
          Serial.println(_activeSlot + 1);
        }
        break;

      case STATE_GATE_OPEN:
        if (nowMs - _stateTimestamp >= GATE_OPEN_HOLD_MS) {
          _gateServo.write(GATE_CLOSED_ANGLE);
          _state = STATE_GATE_CLOSING;
          _stateTimestamp = nowMs;
        }
        break;

      case STATE_GATE_CLOSING:
        if (nowMs - _stateTimestamp >= GATE_CLOSE_SETTLE_MS) {
          _gateServo.detach(); // Conserve battery power once gate is shut
          _state = STATE_DONE;
          Serial.print(F("[GATE-180] Closed slot gate for Slot "));
          Serial.println(_activeSlot + 1);
        }
        break;

      default:
        break;
    }
  }

  /**
   * Indexes the wheel to slotIdx (0..11) via shortest-path 360° servo rotation,
   * then cycles the 180° gate servo open and closed to release 1 pill.
   */
  bool startDispenseSlot(uint8_t slotIdx) {
    if (slotIdx >= NUM_SLOTS || _state != STATE_IDLE) {
      return false;
    }

    _activeSlot = static_cast<int8_t>(slotIdx);

    // Shortest-path slot delta in [-6, +6] across the 12-slot wheel
    int8_t diff = static_cast<int8_t>(slotIdx) - static_cast<int8_t>(_currentSlotIdx);
    int8_t halfSlots = static_cast<int8_t>(NUM_SLOTS / 2);
    if (diff > halfSlots) {
      diff -= static_cast<int8_t>(NUM_SLOTS);
    } else if (diff < -halfSlots) {
      diff += static_cast<int8_t>(NUM_SLOTS);
    }

    uint8_t slotsToMove = static_cast<uint8_t>((diff >= 0) ? diff : -diff);
    _rotationDurationMs = static_cast<unsigned long>(slotsToMove) * static_cast<unsigned long>(_msPerSlot);
    _stateTimestamp = millis();

    if (slotsToMove > 0) {
      int pulseUs = (diff > 0) ? SERVO_360_CW_US : SERVO_360_CCW_US;
      _rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
      _rotorServo.writeMicroseconds(pulseUs);
      _state = STATE_ROTATING;

      Serial.print(F("[ROTOR-360] Rotating "));
      Serial.print(slotsToMove);
      Serial.print(F(" slot(s) ("));
      Serial.print(_rotationDurationMs);
      Serial.print(F(" ms) -> Slot "));
      Serial.println(slotIdx + 1);
    } else {
      _state = STATE_ROTOR_SETTLE;
      Serial.print(F("[ROTOR-360] Already aligned on Slot "));
      Serial.println(slotIdx + 1);
    }

    return true;
  }

  bool isBusy() const {
    return _state != STATE_IDLE;
  }

  uint8_t currentSlotNumber() const {
    if (_activeSlot >= 0 && _state == STATE_ROTATING) {
      return static_cast<uint8_t>(_activeSlot + 1);
    }
    return static_cast<uint8_t>((_currentSlotIdx % NUM_SLOTS) + 1);
  }

  bool consumeSlotResult(uint8_t& slotIdx, bool& pillDropped) {
    if (_state != STATE_DONE || _activeSlot < 0) {
      return false;
    }
    slotIdx = static_cast<uint8_t>(_activeSlot);
    pillDropped = true; // 180° gate open/close cycle completed cleanly

    _activeSlot = -1;
    _state = STATE_IDLE;
    return true;
  }

  /**
   * Short manual jog pulse (+ms CW / -ms CCW) for aligning Slot 1 over the gate during setup.
   */
  void jogRotorMs(int32_t signedMs) {
    if (_state != STATE_IDLE || signedMs == 0) {
      return;
    }
    int pulseUs = (signedMs > 0) ? SERVO_360_CW_US : SERVO_360_CCW_US;
    uint32_t dur = static_cast<uint32_t>((signedMs > 0) ? signedMs : -signedMs);
    if (dur > 5000U) dur = 5000U;

    _rotorServo.attach(PIN_SERVO_ROTATE, SERVO_MIN_PULSE_US, SERVO_MAX_PULSE_US);
    _rotorServo.writeMicroseconds(pulseUs);
    delay(dur);
    _rotorServo.writeMicroseconds(SERVO_360_STOP_US);
    delay(ROTOR_BRAKE_MS);
    _rotorServo.detach();
  }

  void zeroHomeSlot() {
    if (_state != STATE_IDLE) {
      return;
    }
    _currentSlotIdx = 0;
    Serial.println(F("[ROTOR-360] Calibrated current wheel position as Slot 1 (Home)."));
  }

 private:
  enum State : uint8_t {
    STATE_IDLE = 0,
    STATE_ROTATING,
    STATE_ROTOR_BRAKE,
    STATE_ROTOR_SETTLE,
    STATE_GATE_OPEN,
    STATE_GATE_CLOSING,
    STATE_DONE
  };

  Servo _rotorServo; // 360° continuous rotation servo (compartment wheel)
  Servo _gateServo;  // 180° positional servo (slot open/close gate)

  State _state = STATE_IDLE;
  uint8_t _currentSlotIdx = 0;
  int8_t _activeSlot = -1;
  uint16_t _msPerSlot = DEFAULT_360_MS_PER_SLOT;
  unsigned long _rotationDurationMs = 0;
  unsigned long _stateTimestamp = 0;
};

#endif  // DISPENSER_CONTROL_H
