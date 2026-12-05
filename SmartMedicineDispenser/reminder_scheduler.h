#ifndef REMINDER_SCHEDULER_H
#define REMINDER_SCHEDULER_H

#include <Arduino.h>
#include <EEPROM.h>
#include <stddef.h>
#include "config.h"
#include "rtc_manager.h"
#include "dispenser_control.h"
#include "lcd_manager.h"

/**
 * Coordinates the 12-slot (3 medicines x 4 physical single-pill slots) wheel:
 *  - Medicine 1 -> Slots 1..4  (bits 0..3)
 *  - Medicine 2 -> Slots 5..8  (bits 4..7)
 *  - Medicine 3 -> Slots 9..12 (bits 8..11)
 *
 * Persists medicine names, givenQty analytics, slotFilledMask, and up to 16
 * RTC alarms (with skip dates) in checksummed EEPROM so alarms fire reliably
 * offline, and queues IR-verified drop events for Firebase RTDB sync.
 */
class ReminderScheduler {
 public:
  struct MedicineData {
    char name[20];
    uint8_t remainingQty; // 0..4 (derived from its 4 physical slot bits)
    uint16_t givenQty;    // Cumulative quantity dispensed (analytics)
  };

  struct AlarmEntry {
    char alarmKey[24];    // Unique key "<alarmId>_<HHMM>"
    uint8_t medicineId;   // 1..3
    uint8_t hour;         // 0..23
    uint8_t minute;       // 0..59
    uint8_t quantity;     // 1..4 pills to drop
    uint8_t enabled;      // 0 or 1
    uint8_t skipCount;    // 0..MAX_SKIP_DATES
    char skipDates[MAX_SKIP_DATES][11]; // "YYYY-MM-DD"
  };

  struct PendingHistoryEvent {
    uint8_t medicineId;   // 1..3
    char medicineName[20];
    uint8_t slotNumber;   // 1..12
    uint8_t scheduledQty; // 1
    uint8_t dispensedQty; // 1 if IR verified, else 0
    char source[16];      // "rtc_alarm" or "manual_app"
    char status[16];      // "completed" or "failed"
    char dateStr[16];     // "YYYY-MM-DD"
    uint32_t epochSec;
  };

  static constexpr uint8_t MAX_SLOT_JOBS      = 12;
  static constexpr uint8_t MAX_PENDING_EVENTS = 12;

  void begin(RtcManager& rtc, DispenserControl& dispenser, LcdManager& lcd) {
    _rtc = &rtc;
    _dispenser = &dispenser;
    _lcd = &lcd;

    EEPROM.begin(EEPROM_SIZE);
    loadState();

    if (_rtc->isHealthy()) {
      syncDateWithRtc(_rtc->now());
    }
  }

  void setWifiConnected(bool connected) {
    _wifiConnected = connected;
  }

  void update() {
    if (!_rtc || !_dispenser || !_lcd) {
      return;
    }

    // 1. Handle completed single-slot physical dispense
    uint8_t completedSlot = 0;
    bool pillDropped = false;
    if (_dispenser->consumeSlotResult(completedSlot, pillDropped)) {
      handleSlotCompleted(completedSlot, pillDropped);
    }

    // 2. Start next queued physical slot job if dispenser is idle
    if (!_dispenser->isBusy() && _jobCount > 0) {
      SlotJob job = popSlotJob();
      _activeJob = job;
      if (_dispenser->startDispenseSlot(job.slotIdx)) {
        _reminderActive = true;
        _reminderStartMs = millis();
        _dispenser->startAlarm();
        _lcd->showMovingToSlot(job.slotIdx + 1, _state.medicines[job.medIdx].name);
      }
    }

    // 3. Auto-silence buzzer after timeout
    if (_reminderActive && (millis() - _reminderStartMs >= REMINDER_TIMEOUT_MS)) {
      _dispenser->stopAlarm();
      _reminderActive = false;
      Serial.println(F("[REMINDER] Auto-silenced after timeout."));
    }

    if (!_rtc->isHealthy()) {
      _lcd->showRtcError();
      return;
    }

    DateTime now = _rtc->now();
    syncDateWithRtc(now);

    // 4. Evaluate RTC alarms (honoring skipDates!) when idle
    if (!_dispenser->isBusy() && _jobCount == 0) {
      char todayBuf[16];
      snprintf(todayBuf, sizeof(todayBuf), "%04u-%02u-%02u", now.year(), now.month(), now.day());

      for (uint8_t i = 0; i < _state.alarmCount && i < MAX_ALARMS; ++i) {
        const AlarmEntry& a = _state.alarms[i];
        if (!a.enabled || a.medicineId < 1 || a.medicineId > NUM_MEDICINES) {
          continue;
        }
        if (isAlarmTriggeredToday(i)) {
          continue;
        }
        if (isWithinWindow(now, a.hour, a.minute)) {
          markAlarmTriggeredToday(i);
          if (isDateSkipped(a, todayBuf)) {
            Serial.print(F("[ALARM] Skipped by skipDate: "));
            Serial.println(todayBuf);
            continue;
          }
          enqueueMedicineDispense(static_cast<uint8_t>(a.medicineId - 1), a.quantity, "rtc_alarm");
          break;
        }
      }
    }

    // 5. Update 16x2 LCD view
    if (_dispenser->isStepping() && _dispenser->activeSlot() >= 0) {
      uint8_t slotIdx = static_cast<uint8_t>(_dispenser->activeSlot());
      uint8_t medIdx = slotIdx / SLOTS_PER_MEDICINE;
      _lcd->showMovingToSlot(slotIdx + 1, _state.medicines[medIdx].name);
    } else if (_dispenser->isBusy() && _dispenser->activeSlot() >= 0) {
      uint8_t slotIdx = static_cast<uint8_t>(_dispenser->activeSlot());
      _lcd->showDispensingSlot(slotIdx + 1, (slotIdx / SLOTS_PER_MEDICINE) + 1);
    } else if (_reminderActive && _lastMedIdx < NUM_MEDICINES) {
      _lcd->showReminder(_state.medicines[_lastMedIdx].name,
                         _lastSlotNum,
                         _lastDropOk,
                         _state.medicines[_lastMedIdx].remainingQty);
    } else {
      int8_t nextIdx = findNextAlarm(now);
      int8_t nextMed = -1;
      uint8_t nextH = 0, nextM = 0, nextQ = 0;
      if (nextIdx >= 0) {
        nextMed = static_cast<int8_t>(_state.alarms[nextIdx].medicineId);
        nextH = _state.alarms[nextIdx].hour;
        nextM = _state.alarms[nextIdx].minute;
        nextQ = _state.alarms[nextIdx].quantity;
      }
      _lcd->showClockAndStatus(now, _wifiConnected, nextMed, nextH, nextM, nextQ, totalRemaining());
    }
  }

  /**
   * Queues the next 'qty' filled physical slot(s) belonging to medIdx (0..2).
   */
  bool enqueueMedicineDispense(uint8_t medIdx, uint8_t qty, const char* source) {
    if (medIdx >= NUM_MEDICINES || qty == 0) {
      return false;
    }
    uint8_t startSlot = medIdx * SLOTS_PER_MEDICINE;
    uint8_t queued = 0;

    for (uint8_t offset = 0; offset < SLOTS_PER_MEDICINE && queued < qty; ++offset) {
      uint8_t slotIdx = startSlot + offset;
      if ((_state.slotFilledMask & (1U << slotIdx)) != 0 && !isSlotAlreadyQueued(slotIdx)) {
        SlotJob j{};
        j.slotIdx = slotIdx;
        j.medIdx = medIdx;
        snprintf(j.source, sizeof(j.source), "%s", source ? source : "manual_app");
        pushSlotJob(j);
        ++queued;
      }
    }

    if (queued == 0) {
      Serial.print(F("[SCHEDULER] Medicine "));
      Serial.print(medIdx + 1);
      Serial.println(F(" has 0 loaded slots remaining!"));
      if (_lcd) {
        _lcd->showToast(_state.medicines[medIdx].name, "0 Pills Left!", 2000UL);
      }
      return false;
    }

    Serial.print(F("[SCHEDULER] Queued "));
    Serial.print(queued);
    Serial.print(F(" physical slot(s) for "));
    Serial.println(_state.medicines[medIdx].name);
    return true;
  }

  /**
   * Directly queues one exact physical slot (0..11) for bench calibration/testing.
   */
  bool enqueueDirectSlot(uint8_t slotIdx, const char* source) {
    if (slotIdx >= NUM_SLOTS) {
      return false;
    }
    SlotJob j{};
    j.slotIdx = slotIdx;
    j.medIdx = slotIdx / SLOTS_PER_MEDICINE;
    snprintf(j.source, sizeof(j.source), "%s", source ? source : "manual_app");
    pushSlotJob(j);
    return true;
  }

  bool acknowledgeReminder() {
    if (!_dispenser || !_lcd) {
      return false;
    }
    if (_reminderActive) {
      _dispenser->stopAlarm();
      _reminderActive = false;
      _dispenser->beep(60);
      _lcd->showToast("Dose Taken! OK", "Alarm Cleared", 1800UL);
      return true;
    }
    _dispenser->beep(40);
    _lcd->showToast(_wifiConnected ? "Wi-Fi Online" : "Offline Mode", "Syncing RTDB...", 1500UL);
    return false;
  }

  void resetTodayFlags() {
    _state.triggeredMask = 0;
    saveState();
    if (_dispenser && _reminderActive) {
      _dispenser->stopAlarm();
    }
    _reminderActive = false;
    if (_lcd) {
      _lcd->showToast("Alarms Reset", "Ready Today", 1800UL);
    }
    Serial.println(F("[EEPROM] Cleared today's alarm trigger flags."));
  }

  void setMedicineLoadedLocal(uint8_t medIdx, uint8_t loadedCount) {
    if (medIdx >= NUM_MEDICINES) {
      return;
    }
    if (loadedCount > SLOTS_PER_MEDICINE) {
      loadedCount = SLOTS_PER_MEDICINE;
    }
    uint8_t startSlot = medIdx * SLOTS_PER_MEDICINE;
    for (uint8_t i = 0; i < SLOTS_PER_MEDICINE; ++i) {
      uint16_t bit = static_cast<uint16_t>(1U << (startSlot + i));
      if (i < loadedCount) {
        _state.slotFilledMask |= bit;
      } else {
        _state.slotFilledMask &= static_cast<uint16_t>(~bit);
      }
    }
    recomputeRemainingCounts();
    saveState();
  }

  void applyCloudSync(const MedicineData syncedMeds[NUM_MEDICINES],
                      uint16_t syncedSlotMask,
                      const AlarmEntry syncedAlarms[MAX_ALARMS],
                      uint8_t syncedAlarmCount,
                      bool hasCloudSlotMask,
                      bool hasAlarmAuthority,
                      uint32_t cloudAlarmsRevision) {
    if (syncedAlarmCount > MAX_ALARMS) {
      syncedAlarmCount = MAX_ALARMS;
    }

    bool changed = false;

    // Do not overwrite local slot mask while offline drop events are still waiting to upload
    if (_eventCount == 0 && _jobCount == 0 && !_dispenser->isBusy()) {
      for (uint8_t i = 0; i < NUM_MEDICINES; ++i) {
        if (strncmp(_state.medicines[i].name, syncedMeds[i].name, sizeof(MedicineData::name)) != 0 ||
            _state.medicines[i].givenQty != syncedMeds[i].givenQty) {
          snprintf(_state.medicines[i].name, sizeof(MedicineData::name), "%s", syncedMeds[i].name);
          if (syncedMeds[i].givenQty > _state.medicines[i].givenQty) {
            _state.medicines[i].givenQty = syncedMeds[i].givenQty;
          }
          changed = true;
        }
      }
      if (hasCloudSlotMask) {
        uint16_t masked = syncedSlotMask & 0x0FFFU;
        if (_state.slotFilledMask != masked) {
          _state.slotFilledMask = masked;
          recomputeRemainingCounts();
          changed = true;
        }
      }
    }

    // Only modify persisted EEPROM alarms when cloud payload has authoritative alarm data
    // (an alarms map or an alarmsRevision set by the mobile app). Alarms stay stored permanently
    // on ESP8266 EEPROM until the user explicitly deletes or changes them from the mobile app.
    if (hasAlarmAuthority) {
      uint16_t newTrigMask = 0;
      for (uint8_t i = 0; i < syncedAlarmCount; ++i) {
        for (uint8_t old = 0; old < _state.alarmCount; ++old) {
          if (strcmp(_state.alarms[old].alarmKey, syncedAlarms[i].alarmKey) == 0 &&
              isAlarmTriggeredToday(old)) {
            newTrigMask |= static_cast<uint16_t>(1U << i);
            break;
          }
        }
      }

      bool alarmsDiffer = (_state.alarmCount != syncedAlarmCount || _state.triggeredMask != newTrigMask);
      if (!alarmsDiffer) {
        for (uint8_t i = 0; i < syncedAlarmCount; ++i) {
          if (memcmp(&_state.alarms[i], &syncedAlarms[i], sizeof(AlarmEntry)) != 0) {
            alarmsDiffer = true;
            break;
          }
        }
      }

      if (alarmsDiffer) {
        _state.alarmCount = syncedAlarmCount;
        _state.triggeredMask = newTrigMask;
        for (uint8_t i = 0; i < syncedAlarmCount; ++i) {
          _state.alarms[i] = syncedAlarms[i];
        }
        changed = true;
      }

      if (cloudAlarmsRevision > 0 && _state.syncedRevision != cloudAlarmsRevision) {
        _state.syncedRevision = cloudAlarmsRevision;
        changed = true;
      }
    }

    if (changed) {
      saveState();
      Serial.print(F("[SYNC] Persisted to EEPROM: "));
      Serial.print(_state.alarmCount);
      Serial.print(F(" alarm(s), rev="));
      Serial.println(_state.syncedRevision);
    }
  }

  const char* activeApiKey() const {
    if (_state.apiKey[0] != '\0' && strcmp(_state.apiKey, "CHANGE_ME_USER_API_KEY") != 0) {
      return _state.apiKey;
    }
    return USER_API_KEY;
  }

  bool setApiKey(const char* newKey) {
    if (!newKey || strlen(newKey) < 6 || strlen(newKey) >= sizeof(_state.apiKey)) {
      return false;
    }
    snprintf(_state.apiKey, sizeof(_state.apiKey), "%s", newKey);
    saveState();
    Serial.print(F("[EEPROM] Saved API key: "));
    Serial.println(_state.apiKey);
    return true;
  }

  uint32_t syncedRevision() const { return _state.syncedRevision; }

  // Queue accessors for FirebaseClient
  bool peekPendingEvent(PendingHistoryEvent& out) const {
    if (_eventCount == 0) return false;
    out = _eventQueue[_eventHead];
    return true;
  }

  void popPendingEvent() {
    if (_eventCount == 0) return;
    _eventHead = (_eventHead + 1) % MAX_PENDING_EVENTS;
    --_eventCount;
  }

  uint8_t pendingEventCount() const { return _eventCount; }

  const MedicineData& medicine(uint8_t idx) const {
    return _state.medicines[idx < NUM_MEDICINES ? idx : 0];
  }

  uint16_t slotFilledMask() const { return _state.slotFilledMask & 0x0FFFU; }
  uint8_t alarmCount() const { return _state.alarmCount; }
  const AlarmEntry& alarm(uint8_t idx) const {
    return _state.alarms[idx < MAX_ALARMS ? idx : 0];
  }
  bool isAlarmTriggeredToday(uint8_t idx) const {
    return (idx < MAX_ALARMS) && ((_state.triggeredMask & (1U << idx)) != 0);
  }

  uint8_t totalRemaining() const {
    return _state.medicines[0].remainingQty +
           _state.medicines[1].remainingQty +
           _state.medicines[2].remainingQty;
  }

  const char* dispensingStatusString() const {
    if (_rtc && !_rtc->isHealthy()) return "rtc_error";
    if (_dispenser && (_dispenser->isBusy() || _jobCount > 0)) return "dispensing";
    if (_reminderActive) return "reminder_active";
    return "idle";
  }

 private:
  struct SlotJob {
    uint8_t slotIdx; // 0..11
    uint8_t medIdx;  // 0..2
    char source[16];
  };

  struct PersistedState {
    uint16_t magic;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint16_t slotFilledMask; // 12 bits: bit 0 = Slot 1 ... bit 11 = Slot 12
    uint16_t triggeredMask;  // 16 bits for daily alarm deduplication
    uint8_t alarmCount;
    uint32_t syncedRevision; // Confirms latest mobile alarm sync revision
    char apiKey[32];         // Permanent user API key ("SMD-...")
    MedicineData medicines[NUM_MEDICINES];
    AlarmEntry alarms[MAX_ALARMS];
    uint8_t checksum;
  };
  static_assert(sizeof(PersistedState) <= EEPROM_SIZE, "PersistedState exceeds EEPROM_SIZE");

  RtcManager* _rtc = nullptr;
  DispenserControl* _dispenser = nullptr;
  LcdManager* _lcd = nullptr;

  PersistedState _state{};
  bool _wifiConnected = false;

  bool _reminderActive = false;
  unsigned long _reminderStartMs = 0;
  uint8_t _lastMedIdx = 0;
  uint8_t _lastSlotNum = 1;
  bool _lastDropOk = true;

  SlotJob _jobQueue[MAX_SLOT_JOBS]{};
  uint8_t _jobHead = 0;
  uint8_t _jobTail = 0;
  uint8_t _jobCount = 0;
  SlotJob _activeJob{};

  PendingHistoryEvent _eventQueue[MAX_PENDING_EVENTS]{};
  uint8_t _eventHead = 0;
  uint8_t _eventTail = 0;
  uint8_t _eventCount = 0;

  static uint8_t computeChecksum(const PersistedState& s) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&s);
    uint8_t sum = 0x5A;
    for (size_t i = 0; i < offsetof(PersistedState, checksum); ++i) {
      sum ^= bytes[i];
    }
    return sum;
  }

  static bool isValidState(const PersistedState& s) {
    return s.magic == EEPROM_MAGIC &&
           s.checksum == computeChecksum(s) &&
           s.alarmCount <= MAX_ALARMS &&
           s.year >= 2024 && s.year <= 2099 &&
           s.month >= 1 && s.month <= 12 &&
           s.day >= 1 && s.day <= 31;
  }

  void recomputeRemainingCounts() {
    for (uint8_t m = 0; m < NUM_MEDICINES; ++m) {
      uint8_t cnt = 0;
      uint8_t start = m * SLOTS_PER_MEDICINE;
      for (uint8_t off = 0; off < SLOTS_PER_MEDICINE; ++off) {
        if ((_state.slotFilledMask & (1U << (start + off))) != 0) {
          ++cnt;
        }
      }
      _state.medicines[m].remainingQty = cnt;
    }
  }

  void initDefaultState() {
    DateTime seed = (_rtc && _rtc->isHealthy()) ? _rtc->now() : DateTime(2026, 11, 30, 0, 0, 0);
    memset(&_state, 0, sizeof(_state));
    _state.magic = EEPROM_MAGIC;
    _state.year = seed.year();
    _state.month = seed.month();
    _state.day = seed.day();
    _state.slotFilledMask = 0x0FFFU; // All 12 slots loaded initially
    _state.triggeredMask = 0;
    _state.syncedRevision = 0;
    snprintf(_state.apiKey, sizeof(_state.apiKey), "%s", USER_API_KEY);

    snprintf(_state.medicines[0].name, sizeof(MedicineData::name), "Paracetamol");
    snprintf(_state.medicines[1].name, sizeof(MedicineData::name), "Probiotic");
    snprintf(_state.medicines[2].name, sizeof(MedicineData::name), "Vitamin D3");
    recomputeRemainingCounts();

    _state.alarmCount = 0;
    saveState();
  }

  void loadState() {
    PersistedState loaded{};
    EEPROM.get(0, loaded);
    if (isValidState(loaded)) {
      _state = loaded;
      recomputeRemainingCounts();
      Serial.print(F("[EEPROM] Loaded 12-slot state (mask=0x"));
      Serial.print(_state.slotFilledMask, HEX);
      Serial.print(F(", alarms="));
      Serial.print(_state.alarmCount);
      Serial.println(')');
    } else {
      Serial.println(F("[EEPROM] Initializing default 12-slot (3x4) state."));
      initDefaultState();
    }
  }

  void saveState() {
    _state.magic = EEPROM_MAGIC;
    _state.checksum = computeChecksum(_state);
    EEPROM.put(0, _state);
    EEPROM.commit();
  }

  void syncDateWithRtc(const DateTime& now) {
    if (_state.year != now.year() || _state.month != now.month() || _state.day != now.day()) {
      _state.year = now.year();
      _state.month = now.month();
      _state.day = now.day();
      _state.triggeredMask = 0;
      saveState();
      Serial.println(F("[SCHEDULER] Midnight rollover: reset daily alarm trigger flags."));
    }
  }

  void markAlarmTriggeredToday(uint8_t idx) {
    if (idx < MAX_ALARMS) {
      _state.triggeredMask |= static_cast<uint16_t>(1U << idx);
      saveState();
    }
  }

  static bool isDateSkipped(const AlarmEntry& a, const char* todayYmd) {
    for (uint8_t i = 0; i < a.skipCount && i < MAX_SKIP_DATES; ++i) {
      if (strcmp(a.skipDates[i], todayYmd) == 0) {
        return true;
      }
    }
    return false;
  }

  static uint16_t toDayMinutes(uint8_t h, uint8_t m) {
    return static_cast<uint16_t>(h) * 60U + m;
  }

  static bool isWithinWindow(const DateTime& now, uint8_t h, uint8_t m) {
    uint16_t nowMin = toDayMinutes(now.hour(), now.minute());
    uint16_t almMin = toDayMinutes(h, m);
    return nowMin >= almMin && (nowMin - almMin) < DISPENSE_WINDOW_MINUTES;
  }

  int8_t findNextAlarm(const DateTime& now) const {
    uint16_t nowMin = toDayMinutes(now.hour(), now.minute());
    int8_t bestIdx = -1;
    uint16_t bestMin = 24U * 60U + 1U;

    for (uint8_t i = 0; i < _state.alarmCount && i < MAX_ALARMS; ++i) {
      const AlarmEntry& a = _state.alarms[i];
      if (!a.enabled || isAlarmTriggeredToday(i)) continue;
      uint16_t almMin = toDayMinutes(a.hour, a.minute);
      if (almMin >= nowMin && almMin < bestMin) {
        bestMin = almMin;
        bestIdx = static_cast<int8_t>(i);
      }
    }
    return bestIdx;
  }

  bool isSlotAlreadyQueued(uint8_t slotIdx) const {
    for (uint8_t i = 0; i < _jobCount; ++i) {
      uint8_t pos = (_jobHead + i) % MAX_SLOT_JOBS;
      if (_jobQueue[pos].slotIdx == slotIdx) return true;
    }
    return false;
  }

  void pushSlotJob(const SlotJob& j) {
    if (_jobCount >= MAX_SLOT_JOBS) return;
    _jobQueue[_jobTail] = j;
    _jobTail = (_jobTail + 1) % MAX_SLOT_JOBS;
    ++_jobCount;
  }

  SlotJob popSlotJob() {
    SlotJob j = _jobQueue[_jobHead];
    _jobHead = (_jobHead + 1) % MAX_SLOT_JOBS;
    --_jobCount;
    return j;
  }

  void handleSlotCompleted(uint8_t slotIdx, bool pillDropped) {
    if (slotIdx >= NUM_SLOTS) return;
    uint8_t medIdx = slotIdx / SLOTS_PER_MEDICINE;

    if (pillDropped) {
      _state.slotFilledMask &= static_cast<uint16_t>(~(1U << slotIdx));
      recomputeRemainingCounts();
      _state.medicines[medIdx].givenQty += 1;
      saveState();
    }

    _lastMedIdx = medIdx;
    _lastSlotNum = slotIdx + 1;
    _lastDropOk = pillDropped;

    Serial.print(F("[INVENTORY] Slot "));
    Serial.print(slotIdx + 1);
    Serial.print(F(" ("));
    Serial.print(_state.medicines[medIdx].name);
    Serial.print(F("): "));
    Serial.print(pillDropped ? F("VERIFIED DROP") : F("MISSED/JAMMED"));
    Serial.print(F(" | Left="));
    Serial.print(_state.medicines[medIdx].remainingQty);
    Serial.print(F("/4 Given="));
    Serial.println(_state.medicines[medIdx].givenQty);

    enqueuePendingEvent(medIdx, slotIdx + 1, pillDropped, _activeJob.source);
  }

  void enqueuePendingEvent(uint8_t medIdx, uint8_t slotNum, bool ok, const char* source) {
    if (_eventCount >= MAX_PENDING_EVENTS) {
      popPendingEvent();
    }
    PendingHistoryEvent& ev = _eventQueue[_eventTail];
    ev.medicineId = medIdx + 1;
    memcpy(ev.medicineName, _state.medicines[medIdx].name, sizeof(ev.medicineName));
    ev.medicineName[sizeof(ev.medicineName) - 1] = '\0';
    ev.slotNumber = slotNum;
    ev.scheduledQty = 1;
    ev.dispensedQty = ok ? 1 : 0;
    snprintf(ev.source, sizeof(ev.source), "%s", (source && source[0]) ? source : "rtc_alarm");
    snprintf(ev.status, sizeof(ev.status), "%s", ok ? "completed" : "failed");

    if (_rtc && _rtc->isHealthy()) {
      DateTime now = _rtc->now();
      snprintf(ev.dateStr, sizeof(ev.dateStr), "%04u-%02u-%02u", now.year(), now.month(), now.day());
      ev.epochSec = now.unixtime();
    } else {
      snprintf(ev.dateStr, sizeof(ev.dateStr), "2026-01-01");
      ev.epochSec = 0;
    }

    _eventTail = (_eventTail + 1) % MAX_PENDING_EVENTS;
    ++_eventCount;
  }
};

#endif  // REMINDER_SCHEDULER_H
