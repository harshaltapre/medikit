#ifndef FIREBASE_CLIENT_H
#define FIREBASE_CLIENT_H

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "config.h"
#include "rtc_manager.h"
#include "dispenser_control.h"
#include "reminder_scheduler.h"

/**
 * Direct Firebase Realtime Database HTTPS REST client (.json endpoints) —
 * authenticated and scoped by the user's permanent SMD-... API key!
 *
 * Works on the FREE Firebase Spark tier with zero paid Cloud Functions needed:
 *  - GET   /apiKeys/{USER_API_KEY}/status.json
 *  - GET   /apiKeys/{USER_API_KEY}/dispenser/{DEVICE_ID}.json          -> medicines, alarms, alarmsRevision, manualCommand, rtcSyncEpoch
 *  - PATCH /apiKeys/{USER_API_KEY}/dispenser/{DEVICE_ID}/status.json   -> live hardware telemetry (online, RTC, currentSlot, syncedAlarmCount, syncedRevision, wifiRssi)
 *  - POST  /apiKeys/{USER_API_KEY}/dispenser/{DEVICE_ID}/history.json  -> IR-verified drop events (updates app Analytics)
 */
class FirebaseClient {
 public:
  void begin(RtcManager& rtc, DispenserControl& dispenser, ReminderScheduler& scheduler) {
    _rtc = &rtc;
    _dispenser = &dispenser;
    _scheduler = &scheduler;

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);

    if (isWifiConfigured()) {
      WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASS);
      Serial.print(F("[WIFI] Connecting to "));
      Serial.println(WIFI_STA_SSID);
    } else {
      Serial.println(F("[WIFI] SSID placeholder in config.h — running offline on DS3231 RTC."));
    }

    if (!hasValidApiKey()) {
      Serial.println(F("[APIKEY] Not set yet! Paste your SMD-... key in config.h or send: APIKEY SMD-..."));
    }
  }

  void requestImmediateSync() {
    _forceSync = true;
    _keyRevoked = false;
  }

  bool isConnected() const {
    return WiFi.status() == WL_CONNECTED;
  }

  bool isKeyRevoked() const {
    return _keyRevoked;
  }

  void update() {
    if (!_scheduler || !_dispenser) {
      return;
    }

    bool connected = isConnected();
    _scheduler->setWifiConnected(connected);

    if (connected && !_wasConnected) {
      _wasConnected = true;
      _forceSync = true;
      Serial.print(F("[WIFI] Connected! IP: "));
      Serial.println(WiFi.localIP());
    } else if (!connected && _wasConnected) {
      _wasConnected = false;
      Serial.println(F("[WIFI] Disconnected — offline DS3231 RTC alarms in EEPROM remain active."));
    }

    // Never interrupt active servo timing while rotating or opening the slot gate
    if (!connected || !isFirebaseConfigured() || _dispenser->isBusy()) {
      return;
    }

    if (_scheduler->consumeImmediateTelemetryFlag()) {
      _forceSync = true;
    }

    unsigned long nowMs = millis();

    // 1. Flush dispense events immediately so MediKit Android App displays real-time drops
    ReminderScheduler::PendingHistoryEvent ev{};
    if (!_keyRevoked && _scheduler->peekPendingEvent(ev)) {
      if (nowMs - _lastPushMs >= 800UL) {
        _lastPushMs = nowMs;
        if (pushHistoryAndStock(ev)) {
          _scheduler->popPendingEvent();
        }
      }
      return;
    }

    // 2. Periodic API-key verification, config/alarm/manual-command pull, and telemetry heartbeat
    if (_forceSync || (nowMs - _lastSyncMs >= FIREBASE_SYNC_INTERVAL_MS)) {
      _forceSync = false;
      _lastSyncMs = nowMs;

      if (!verifyApiKeyActive()) {
        return;
      }

      uint32_t prevRev = _scheduler->syncedRevision();
      uint8_t prevAlarms = _scheduler->alarmCount();

      pullDeviceConfig();
      sendHeartbeat();

      if (_scheduler->syncedRevision() != prevRev || _scheduler->alarmCount() != prevAlarms) {
        Serial.println(F("[TELEMETRY] Confirmed updated EEPROM alarms & revision back to MediKit app."));
      }
    }
  }

 private:
  RtcManager* _rtc = nullptr;
  DispenserControl* _dispenser = nullptr;
  ReminderScheduler* _scheduler = nullptr;

  bool _wasConnected = false;
  bool _forceSync = false;
  bool _keyRevoked = false;
  unsigned long _lastSyncMs = 0;
  unsigned long _lastPushMs = 0;
  char _lastManualCmdId[32]{};

  static bool isWifiConfigured() {
    return strlen(WIFI_STA_SSID) > 0 && strcmp(WIFI_STA_SSID, "YOUR_WIFI_SSID") != 0;
  }

  bool hasValidApiKey() const {
    if (!_scheduler) return false;
    const char* key = _scheduler->activeApiKey();
    return key && strlen(key) >= 6 && strcmp(key, "CHANGE_ME_USER_API_KEY") != 0;
  }

  bool isFirebaseConfigured() const {
    return strlen(FIREBASE_RTDB_URL) > 10 && strlen(DEVICE_ID) > 0 && hasValidApiKey();
  }

  String buildApiKeyRootUrl(const char* subPath) const {
    String url;
    url.reserve(192);
    url += FIREBASE_RTDB_URL;
    url += F("/apiKeys/");
    url += _scheduler->activeApiKey();
    if (subPath && subPath[0]) {
      url += subPath;
    }
    url += F(".json");
    if (strlen(FIREBASE_DB_AUTH) > 0) {
      url += F("?auth=");
      url += FIREBASE_DB_AUTH;
    }
    return url;
  }

  String buildDispenserUrl(const char* subPath) const {
    String path;
    path.reserve(96);
    path += F("/dispenser/");
    path += DEVICE_ID;
    if (subPath && subPath[0]) {
      path += subPath;
    }
    return buildApiKeyRootUrl(path.c_str());
  }

  bool verifyApiKeyActive() {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(HTTPS_TIMEOUT_MS);

    if (!https.begin(client, buildApiKeyRootUrl("/status"))) {
      return false;
    }
    int code = https.GET();
    String payload = (code == HTTP_CODE_OK) ? https.getString() : String();
    https.end();

    if (code != HTTP_CODE_OK) {
      return true; // Network hiccup; allow normal retry on next cycle
    }

    if (payload.indexOf(F("revoked")) >= 0) {
      if (!_keyRevoked) {
        Serial.println(F("[APIKEY] Key revoked in MediKit app! Update USER_API_KEY or send: APIKEY <new_key>"));
        Serial.println(F("[APIKEY] Existing EEPROM RTC alarms will keep dispensing offline."));
      }
      _keyRevoked = true;
      return false;
    }

    _keyRevoked = false;
    return true;
  }

  bool sendHeartbeat() {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(HTTPS_TIMEOUT_MS);

    if (!https.begin(client, buildDispenserUrl("/status"))) {
      return false;
    }
    https.addHeader(F("Content-Type"), F("application/json"));

    char rtcBuf[32] = "RTC_ERR";
    if (_rtc && _rtc->isHealthy()) {
      DateTime dt = _rtc->now();
      snprintf(rtcBuf, sizeof(rtcBuf), "%04u-%02u-%02u %02u:%02u:%02u",
               dt.year(), dt.month(), dt.day(), dt.hour(), dt.minute(), dt.second());
    }

    // Stream live hardware telemetry back to the Android app via API-key scoped RTDB path
    String body;
    body.reserve(320);
    body += F("{\"online\":true,\"lastSeenMs\":{\".sv\":\"timestamp\"},\"rtcTime\":\"");
    body += rtcBuf;
    body += F("\",\"dispensingState\":\"");
    body += _scheduler->dispensingStatusString();
    body += F("\",\"slotFilledMask\":");
    body += String(_scheduler->slotFilledMask());
    body += F(",\"currentSlot\":");
    body += String(_dispenser->currentSlotNumber());
    body += F(",\"syncedAlarmCount\":");
    body += String(_scheduler->alarmCount());
    body += F(",\"syncedRevision\":");
    body += String(_scheduler->syncedRevision());
    body += F(",\"wifiRssi\":");
    body += String(WiFi.RSSI());
    body += F(",\"pendingOfflineEvents\":");
    body += String(_scheduler->pendingEventCount());
    body += '}';

    int code = https.PATCH(body);
    https.end();
    return (code >= 200 && code < 300);
  }

  bool pushHistoryAndStock(const ReminderScheduler::PendingHistoryEvent& ev) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(HTTPS_TIMEOUT_MS);

    // 1. POST history entry
    if (!https.begin(client, buildDispenserUrl("/history"))) {
      return false;
    }
    https.addHeader(F("Content-Type"), F("application/json"));

    String body;
    body.reserve(280);
    body += F("{\"medicineId\":");
    body += String(ev.medicineId);
    body += F(",\"medicineName\":\"");
    body += ev.medicineName;
    body += F("\",\"slotNumber\":");
    body += String(ev.slotNumber);
    body += F(",\"scheduledQty\":");
    body += String(ev.scheduledQty);
    body += F(",\"dispensedQty\":");
    body += String(ev.dispensedQty);
    body += F(",\"source\":\"");
    body += ev.source;
    body += F("\",\"status\":\"");
    body += ev.status;
    body += F("\",\"dateStr\":\"");
    body += ev.dateStr;
    body += F("\",\"timestampMs\":{\".sv\":\"timestamp\"}}");

    int code = https.POST(body);
    https.end();
    if (code < 200 || code >= 300) {
      Serial.print(F("[RTDB] History POST failed: "));
      Serial.println(code);
      return false;
    }

    // 2. PATCH medicine remainingQty + givenQty analytics & updated slotFilledMask
    uint8_t medIdx = (ev.medicineId >= 1 && ev.medicineId <= NUM_MEDICINES) ? (ev.medicineId - 1) : 0;
    const ReminderScheduler::MedicineData& m = _scheduler->medicine(medIdx);

    char medPath[24];
    snprintf(medPath, sizeof(medPath), "/medicines/med%u", static_cast<unsigned>(ev.medicineId));
    if (https.begin(client, buildDispenserUrl(medPath))) {
      https.addHeader(F("Content-Type"), F("application/json"));
      String mBody = String("{\"remainingQty\":") + m.remainingQty + ",\"givenQty\":" + m.givenQty + "}";
      https.PATCH(mBody);
      https.end();
    }

    sendHeartbeat();
    Serial.print(F("[RTDB] Uploaded verified drop telemetry for Slot "));
    Serial.println(ev.slotNumber);
    return true;
  }

  bool pullDeviceConfig() {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(HTTPS_TIMEOUT_MS);

    if (!https.begin(client, buildDispenserUrl(""))) {
      return false;
    }
    int code = https.GET();
    if (code != HTTP_CODE_OK) {
      Serial.print(F("[RTDB] Sync GET error: "));
      Serial.println(code);
      https.end();
      return false;
    }

    String payload = https.getString();
    https.end();

    if (payload == "null" || payload.length() < 2) {
      return true;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload);
    if (err) {
      Serial.print(F("[RTDB] JSON parse error: "));
      Serial.println(err.c_str());
      return false;
    }

    // Auto-sync DS3231 RTC if phone wrote rtcSyncEpoch and local clock drifted > 90 s
    uint32_t syncEpoch = doc["rtcSyncEpoch"] | 0UL;
    if (syncEpoch > 1700000000UL && _rtc && _rtc->isHealthy()) {
      uint32_t localEpoch = _rtc->now().unixtime();
      uint32_t diff = (syncEpoch > localEpoch) ? (syncEpoch - localEpoch) : (localEpoch - syncEpoch);
      if (diff > 90UL) {
        _rtc->setDateTime(DateTime(syncEpoch));
        Serial.println(F("[RTC] Auto-synced DS3231 clock from MediKit app timestamp."));
      }
    }

    // Parse 3 medicines
    ReminderScheduler::MedicineData meds[NUM_MEDICINES]{};
    for (uint8_t i = 0; i < NUM_MEDICINES; ++i) {
      meds[i] = _scheduler->medicine(i);
      char key[8];
      snprintf(key, sizeof(key), "med%u", static_cast<unsigned>(i + 1));
      JsonObject mo = doc["medicines"][key];
      if (!mo.isNull()) {
        const char* name = mo["name"] | meds[i].name;
        snprintf(meds[i].name, sizeof(meds[i].name), "%s", name);
        meds[i].remainingQty = mo["remainingQty"] | meds[i].remainingQty;
        meds[i].givenQty = mo["givenQty"] | meds[i].givenQty;
      }
    }

    bool hasMask = !doc["status"]["slotFilledMask"].isNull();
    uint16_t cloudMask = doc["status"]["slotFilledMask"] | _scheduler->slotFilledMask();

    uint32_t cloudAlarmsRevision = doc["alarmsRevision"] | 0UL;
    bool hasAlarmsObj = doc["alarms"].is<JsonObject>();
    // Authoritative whenever mobile app has written alarms OR bumped alarmsRevision (including deleting all alarms)
    bool hasAlarmAuthority = hasAlarmsObj || (cloudAlarmsRevision > 0UL);

    ReminderScheduler::AlarmEntry alarms[MAX_ALARMS]{};
    uint8_t alarmCount = 0;
    if (hasAlarmsObj) {
      JsonObject alarmsObj = doc["alarms"].as<JsonObject>();
      for (JsonPair kv : alarmsObj) {
        JsonObject ao = kv.value().as<JsonObject>();
        if (ao.isNull()) continue;

        uint8_t medId = ao["medicineId"] | 0;
        if (medId < 1 || medId > NUM_MEDICINES) continue;
        uint8_t qty = ao["quantity"] | 1;
        if (qty == 0) qty = 1;
        if (qty > SLOTS_PER_MEDICINE) qty = SLOTS_PER_MEDICINE;
        uint8_t en = (ao["enabled"] | true) ? 1 : 0;

        JsonArray timesArr = ao["times"].as<JsonArray>();
        for (JsonVariant tv : timesArr) {
          if (alarmCount >= MAX_ALARMS) break;
          const char* tStr = tv.as<const char*>();
          unsigned int hh = 0, mm = 0;
          if (!tStr || sscanf(tStr, "%u:%u", &hh, &mm) != 2 || hh >= 24 || mm >= 60) {
            continue;
          }
          ReminderScheduler::AlarmEntry& dst = alarms[alarmCount++];
          snprintf(dst.alarmKey, sizeof(dst.alarmKey), "%.16s_%02u%02u", kv.key().c_str(), hh, mm);
          dst.medicineId = medId;
          dst.hour = static_cast<uint8_t>(hh);
          dst.minute = static_cast<uint8_t>(mm);
          dst.quantity = qty;
          dst.enabled = en;
          dst.skipCount = 0;

          JsonArray skipArr = ao["skipDates"].as<JsonArray>();
          for (JsonVariant sv : skipArr) {
            if (dst.skipCount >= MAX_SKIP_DATES) break;
            const char* dStr = sv.as<const char*>();
            if (dStr && strlen(dStr) == 10) {
              snprintf(dst.skipDates[dst.skipCount++], 11, "%s", dStr);
            }
          }
        }
      }
    }

    _scheduler->applyCloudSync(
        meds,
        cloudMask,
        alarms,
        alarmCount,
        hasMask,
        hasAlarmAuthority,
        cloudAlarmsRevision);

    // Check remote manualCommand ("Drop 1 Pill" button in MediKit app)
    JsonObject cmd = doc["manualCommand"].as<JsonObject>();
    if (!cmd.isNull()) {
      const char* status = cmd["status"] | "";
      const char* reqId = cmd["requestId"] | "";
      uint8_t medId = cmd["medicineId"] | 0;
      uint8_t qty = cmd["quantity"] | 1;

      if (strcmp(status, "pending") == 0 &&
          strlen(reqId) > 0 &&
          strcmp(reqId, _lastManualCmdId) != 0 &&
          medId >= 1 && medId <= NUM_MEDICINES) {
        snprintf(_lastManualCmdId, sizeof(_lastManualCmdId), "%s", reqId);
        bool ok = _scheduler->enqueueMedicineDispense(medId - 1, qty, "manual_app");
        markManualCommandStatus(ok ? "completed" : "failed");
      }
    }
    return true;
  }

  void markManualCommandStatus(const char* statusStr) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(HTTPS_TIMEOUT_MS);
    if (https.begin(client, buildDispenserUrl("/manualCommand"))) {
      https.addHeader(F("Content-Type"), F("application/json"));
      String body = String("{\"status\":\"") + statusStr + "\"}";
      https.PATCH(body);
      https.end();
    }
  }
};

#endif  // FIREBASE_CLIENT_H
