#ifndef LCD_MANAGER_H
#define LCD_MANAGER_H

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <RTClib.h>
#include "config.h"

/**
 * Flicker-free 16x2 I2C LCD manager for the 12-slot (3 medicines x 4 slots) dispenser.
 */
class LcdManager {
 public:
  void begin() {
    for (uint8_t r = 0; r < LCD_ROWS; ++r) {
      _rowCache[r][0] = '\0';
    }

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.beginTransmission(LCD_I2C_ADDR);
    if (Wire.endTransmission() != 0) {
      Serial.print(F("[LCD] Warning: No I2C ACK at address 0x"));
      Serial.println(LCD_I2C_ADDR, HEX);
    }

    _lcd.init();
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    _lcd.backlight();
    _lcd.clear();
  }

  void update() {
    if (_toastActive && (millis() - _toastStartMs >= _toastDurationMs)) {
      _toastActive = false;
    }
  }

  void showStartupBanner() {
    printLine(0, "MediKit 12-Slot");
    printLine(1, "3 Meds x 4 Pills");
  }

  void showClockAndStatus(const DateTime& now,
                          bool wifiConnected,
                          int8_t nextMedId,
                          uint8_t nextHour,
                          uint8_t nextMinute,
                          uint8_t nextQty,
                          uint8_t totalLeft) {
    if (_toastActive) {
      return;
    }

    char line0[32];
    char line1[32];

    snprintf(line0, sizeof(line0), "%02u:%02u:%02u %s",
             now.hour(), now.minute(), now.second(),
             wifiConnected ? "[Wi-Fi]" : "[Local]");

    if (nextMedId >= 1 && nextMedId <= NUM_MEDICINES) {
      snprintf(line1, sizeof(line1), "M%u %02u:%02u x%u L:%2u",
               static_cast<unsigned>(nextMedId),
               nextHour, nextMinute, nextQty,
               static_cast<unsigned>(totalLeft));
    } else if (totalLeft <= 3) {
      snprintf(line1, sizeof(line1), "Low Stock %u/12!", static_cast<unsigned>(totalLeft));
    } else {
      snprintf(line1, sizeof(line1), "Ready  %2u/12Left", static_cast<unsigned>(totalLeft));
    }

    printLine(0, line0);
    printLine(1, line1);
  }

  void showMovingToSlot(uint8_t slotNum, const char* medName) {
    _toastActive = false;
    char line0[32];
    snprintf(line0, sizeof(line0), "Moving Slot %02u..", static_cast<unsigned>(slotNum));
    printLine(0, line0);
    printLine(1, (medName && medName[0]) ? medName : "Indexing Wheel");
  }

  void showDispensingSlot(uint8_t slotNum, uint8_t medId) {
    _toastActive = false;
    char line0[32];
    snprintf(line0, sizeof(line0), "Drop S%02u (Med %u)",
             static_cast<unsigned>(slotNum),
             static_cast<unsigned>(medId));
    printLine(0, line0);
    printLine(1, "Checking IR...");
  }

  void showReminder(const char* medName, uint8_t slotNum, bool ok, uint8_t medLeft) {
    _toastActive = false;
    char line0[32];
    char line1[32];
    snprintf(line0, sizeof(line0), "Take %s", (medName && medName[0]) ? medName : "Medicine");
    snprintf(line1, sizeof(line1), "S%02u %s Left:%u/4",
             static_cast<unsigned>(slotNum),
             ok ? "OK" : "MISS",
             static_cast<unsigned>(medLeft));
    printLine(0, line0);
    printLine(1, line1);
  }

  void showRtcError() {
    if (_toastActive) {
      return;
    }
    printLine(0, "RTC ERROR!");
    printLine(1, "Check I2C Wiring");
  }

  void showToast(const char* line0, const char* line1, unsigned long durationMs = 2000UL) {
    _toastActive = true;
    _toastStartMs = millis();
    _toastDurationMs = durationMs;
    printLine(0, line0 ? line0 : "");
    printLine(1, line1 ? line1 : "");
  }

 private:
  LiquidCrystal_I2C _lcd{LCD_I2C_ADDR, LCD_COLS, LCD_ROWS};
  char _rowCache[LCD_ROWS][LCD_COLS + 1]{};
  bool _toastActive = false;
  unsigned long _toastStartMs = 0;
  unsigned long _toastDurationMs = 0;

  void printLine(uint8_t row, const char* text) {
    if (row >= LCD_ROWS) {
      return;
    }
    char formatted[LCD_COLS + 1];
    size_t len = text ? strlen(text) : 0;
    for (uint8_t i = 0; i < LCD_COLS; ++i) {
      formatted[i] = (i < len) ? text[i] : ' ';
    }
    formatted[LCD_COLS] = '\0';

    if (strncmp(formatted, _rowCache[row], LCD_COLS) == 0) {
      return;
    }
    memcpy(_rowCache[row], formatted, LCD_COLS + 1);
    _lcd.setCursor(0, row);
    _lcd.print(formatted);
  }
};

#endif  // LCD_MANAGER_H
