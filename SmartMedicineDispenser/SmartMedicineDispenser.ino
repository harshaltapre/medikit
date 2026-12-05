#include <Arduino.h>
#include "config.h"
#include "rtc_manager.h"
#include "lcd_manager.h"
#include "dispenser_control.h"
#include "reminder_scheduler.h"
#include "firebase_client.h"

namespace {

#if !USE_ULN2003_28BYJ48
struct DebouncedButton {
  uint8_t pin;
  bool lastRaw;
  bool stableState;
  unsigned long lastChangeMs;
  unsigned long pressedSinceMs;
  bool longPressHandled;

  void init(uint8_t inputPin) {
    pin = inputPin;
    pinMode(pin, INPUT_PULLUP);
    resetSample();
  }

  void resetSample() {
    bool current = (digitalRead(pin) == HIGH);
    lastRaw = current;
    stableState = current;
    lastChangeMs = millis();
    pressedSinceMs = current ? 0 : millis();
    longPressHandled = false;
  }

  void poll(bool& fellEdge, bool& roseEdge) {
    fellEdge = false;
    roseEdge = false;
    bool raw = (digitalRead(pin) == HIGH);
    unsigned long nowMs = millis();

    if (raw != lastRaw) {
      lastRaw = raw;
      lastChangeMs = nowMs;
    }

    if ((nowMs - lastChangeMs) >= BTN_DEBOUNCE_MS && raw != stableState) {
      stableState = raw;
      if (!stableState) {
        pressedSinceMs = nowMs;
        longPressHandled = false;
        fellEdge = true;
      } else {
        roseEdge = true;
      }
    }
  }

  bool isPressed() const { return !stableState; }
};

DebouncedButton btnAck;
bool buttonsArmed = false;
#endif

RtcManager rtcManager;
LcdManager lcdManager;
DispenserControl dispenser;
ReminderScheduler scheduler;
FirebaseClient firebaseClient;

char serialLine[96];
size_t serialLen = 0;

void printHelp() {
  Serial.println(F("\n--- MediKit 12-Slot (3 Meds x 4 Pills) Commands ---"));
  Serial.println(F("  HELP                        Show commands"));
  Serial.println(F("  STATUS                      Print RTC, Wi-Fi, 12 slots & alarms"));
  Serial.println(F("  DROP <med 1..3> [qty 1..4]  Dispense next filled slot(s) of Medicine"));
  Serial.println(F("  SLOT <1..12>                Directly test physical Slot 1..12"));
  Serial.println(F("  LOAD <med 1..3> <0..4>      Set loaded pill slots for a Medicine"));
  Serial.println(F("  STEP <+/-steps>             Nudge stepper for wheel alignment"));
  Serial.println(F("  HOME                        Calibrate current position as Slot 1"));
  Serial.println(F("  APIKEY <SMD-...>            Save MediKit permanent API key in EEPROM"));
  Serial.println(F("  SYNC                        Sync immediately with Firebase RTDB"));
  Serial.println(F("  RESET                       Clear today's triggered alarm flags"));
  Serial.println(F("  SET YYYY-MM-DD HH:MM:SS     Set DS3231 RTC date & time"));
  Serial.println(F("---------------------------------------------------\n"));
}

void printStatus() {
  Serial.println(F("\n=== MediKit 12-Slot Dispenser Status ==="));
  Serial.print(F("Driver      : "));
#if USE_ULN2003_28BYJ48
  Serial.println(F("28BYJ-48 + ULN2003 (5V, 4-wire)"));
#else
  Serial.println(F("NEMA 17 + A4988 (STEP/DIR)"));
#endif

  Serial.print(F("RTC Health  : "));
  Serial.println(rtcManager.isHealthy() ? F("OK") : F("ERROR"));
  if (rtcManager.isHealthy()) {
    DateTime dt = rtcManager.now();
    char buf[32];
    snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
             dt.year(), dt.month(), dt.day(), dt.hour(), dt.minute(), dt.second());
    Serial.print(F("RTC Time    : "));
    Serial.println(buf);
  }

  Serial.print(F("Wi-Fi       : "));
  if (firebaseClient.isConnected()) {
    Serial.print(F("Connected ("));
    Serial.print(WiFi.localIP());
    Serial.println(')');
  } else {
    Serial.println(F("Offline (RTC active)"));
  }

  Serial.print(F("API Key     : "));
  Serial.print(scheduler.activeApiKey());
  if (firebaseClient.isKeyRevoked()) {
    Serial.print(F("  [REVOKED]"));
  }
  Serial.println();
  Serial.print(F("Device ID   : "));
  Serial.println(DEVICE_ID);
  Serial.print(F("Wheel Slot  : Slot "));
  Serial.println(dispenser.currentSlotNumber());
  Serial.print(F("IR Sensor   : "));
  Serial.println(dispenser.isIrBeamBlocked() ? F("BLOCKED") : F("Clear"));
  Serial.print(F("State       : "));
  Serial.println(scheduler.dispensingStatusString());
  Serial.print(F("Slot Mask   : 0x"));
  Serial.println(scheduler.slotFilledMask(), HEX);
  Serial.print(F("Alarm Rev   : "));
  Serial.println(scheduler.syncedRevision());
  Serial.print(F("Sync Queue  : "));
  Serial.print(scheduler.pendingEventCount());
  Serial.println(F(" pending event(s)"));

  Serial.println(F("Medicines (3 x 4 Physical Slots):"));
  for (uint8_t i = 0; i < NUM_MEDICINES; ++i) {
    const ReminderScheduler::MedicineData& m = scheduler.medicine(i);
    uint8_t sStart = i * SLOTS_PER_MEDICINE + 1;
    uint8_t sEnd = sStart + SLOTS_PER_MEDICINE - 1;
    char line[96];
    snprintf(line, sizeof(line), "  [M%u Slots %02u-%02u] %-16s Left=%u/4  Given=%u",
             static_cast<unsigned>(i + 1),
             static_cast<unsigned>(sStart),
             static_cast<unsigned>(sEnd),
             m.name,
             static_cast<unsigned>(m.remainingQty),
             static_cast<unsigned>(m.givenQty));
    Serial.println(line);
  }

  Serial.println(F("Alarms:"));
  uint8_t ac = scheduler.alarmCount();
  if (ac == 0) {
    Serial.println(F("  (none)"));
  }
  for (uint8_t i = 0; i < ac && i < MAX_ALARMS; ++i) {
    const ReminderScheduler::AlarmEntry& a = scheduler.alarm(i);
    char line[96];
    snprintf(line, sizeof(line), "  (%2u) M%u  %02u:%02u  qty=%u  %-8s  %-9s  skips=%u",
             static_cast<unsigned>(i + 1),
             static_cast<unsigned>(a.medicineId),
             static_cast<unsigned>(a.hour),
             static_cast<unsigned>(a.minute),
             static_cast<unsigned>(a.quantity),
             a.enabled ? "ENABLED" : "DISABLED",
             scheduler.isAlarmTriggeredToday(i) ? "DONE" : "PENDING",
             static_cast<unsigned>(a.skipCount));
    Serial.println(line);
  }
  Serial.println(F("========================================\n"));
}

void handleSetTime(const char* args) {
  unsigned int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
  if (sscanf(args, "%u-%u-%u %u:%u:%u", &y, &m, &d, &hh, &mm, &ss) != 6) {
    Serial.println(F("[CMD] Usage: SET YYYY-MM-DD HH:MM:SS"));
    return;
  }
  DateTime dt(static_cast<uint16_t>(y), static_cast<uint8_t>(m), static_cast<uint8_t>(d),
              static_cast<uint8_t>(hh), static_cast<uint8_t>(mm), static_cast<uint8_t>(ss));
  if (!RtcManager::isValidDateTime(dt)) {
    Serial.println(F("[CMD] Invalid date/time."));
    return;
  }
  if (rtcManager.setDateTime(dt)) {
    Serial.println(F("[CMD] DS3231 RTC updated."));
    lcdManager.showToast("RTC Time Set!", "Clock Updated", 1800UL);
  } else {
    Serial.println(F("[CMD] RTC update failed."));
  }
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
  } else if (strcasecmp(cmd, "HOME") == 0) {
    dispenser.zeroStepperHome();
  } else if (strcasecmp(cmd, "SYNC") == 0) {
    firebaseClient.requestImmediateSync();
    Serial.println(F("[CMD] Immediate Firebase RTDB sync requested."));
  } else if (strcasecmp(cmd, "RESET") == 0) {
    scheduler.resetTodayFlags();
  } else if (strncasecmp(cmd, "DROP", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int med = 0, qty = 1;
    if (sscanf(cmd + 5, "%d %d", &med, &qty) >= 1 &&
        med >= 1 && med <= NUM_MEDICINES && qty >= 1 && qty <= SLOTS_PER_MEDICINE) {
      scheduler.enqueueMedicineDispense(static_cast<uint8_t>(med - 1), static_cast<uint8_t>(qty), "manual_app");
    } else {
      Serial.println(F("[CMD] Usage: DROP <med 1..3> [qty 1..4]"));
    }
  } else if (strncasecmp(cmd, "SLOT", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int slot = atoi(cmd + 5);
    if (slot >= 1 && slot <= NUM_SLOTS) {
      scheduler.enqueueDirectSlot(static_cast<uint8_t>(slot - 1), "manual_app");
    } else {
      Serial.println(F("[CMD] Usage: SLOT <1..12>"));
    }
  } else if (strncasecmp(cmd, "LOAD", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    int med = 0, qty = -1;
    if (sscanf(cmd + 5, "%d %d", &med, &qty) == 2 &&
        med >= 1 && med <= NUM_MEDICINES && qty >= 0 && qty <= SLOTS_PER_MEDICINE) {
      scheduler.setMedicineLoadedLocal(static_cast<uint8_t>(med - 1), static_cast<uint8_t>(qty));
      printStatus();
    } else {
      Serial.println(F("[CMD] Usage: LOAD <med 1..3> <0..4>"));
    }
  } else if (strncasecmp(cmd, "APIKEY", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t')) {
    const char* keyArg = cmd + 7;
    while (*keyArg == ' ' || *keyArg == '\t') ++keyArg;
    if (scheduler.setApiKey(keyArg)) {
      firebaseClient.requestImmediateSync();
      lcdManager.showToast("API Key Saved!", "Syncing Cloud...", 1800UL);
    } else {
      Serial.println(F("[CMD] Usage: APIKEY SMD-XXXXXXXXXXXXXXXXXXXX"));
    }
  } else if (strncasecmp(cmd, "STEP", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t')) {
    dispenser.nudgeStepper(static_cast<int32_t>(atol(cmd + 5)));
  } else if (strncasecmp(cmd, "SET", 3) == 0 && (cmd[3] == ' ' || cmd[3] == '\t')) {
    handleSetTime(cmd + 4);
  } else {
    Serial.print(F("[CMD] Unknown command: "));
    Serial.println(cmd);
    printHelp();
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
    } else if (serialLen < sizeof(serialLine) - 1) {
      serialLine[serialLen++] = c;
    }
  }
}

void pollButtons() {
#if !USE_ULN2003_28BYJ48
  if (!buttonsArmed) {
    if (millis() >= BTN_BOOT_GUARD_MS) {
      btnAck.resetSample();
      buttonsArmed = true;
    }
    return;
  }
  bool fell = false, rose = false;
  btnAck.poll(fell, rose);
  if (btnAck.isPressed() && !btnAck.longPressHandled &&
      (millis() - btnAck.pressedSinceMs >= BTN_LONG_PRESS_MS)) {
    btnAck.longPressHandled = true;
    scheduler.resetTodayFlags();
    dispenser.beep(150);
    return;
  }
  if (rose && !btnAck.longPressHandled) {
    if (!scheduler.acknowledgeReminder()) {
      firebaseClient.requestImmediateSync();
    }
  }
#endif
}

}  // namespace

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  delay(200);
  Serial.println(F("\nMediKit 12-Slot (3 Meds x 4 Pills) Smart Dispenser Starting..."));

  lcdManager.begin();
  lcdManager.showStartupBanner();

  rtcManager.begin();
  dispenser.begin();
  scheduler.begin(rtcManager, dispenser, lcdManager);
  firebaseClient.begin(rtcManager, dispenser, scheduler);

#if !USE_ULN2003_28BYJ48
  btnAck.init(PIN_BTN_ACK);
#endif

  delay(800);
  printHelp();
  printStatus();
}

void loop() {
  rtcManager.update();
  lcdManager.update();
  dispenser.update();
  scheduler.update();
  firebaseClient.update();
  pollButtons();
  pollSerial();
}
