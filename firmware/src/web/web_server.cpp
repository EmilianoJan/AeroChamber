#include "web/web_server.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_system.h>

#include "config.h"

namespace aerochamber {

void WebServerManager::begin() {
  char session[17];
  snprintf(session, sizeof(session), "%08lx%08lx",
           static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()));
  sessionId_ = session;
  Serial.printf("Reset reason: %d; session: %s; free heap: %u bytes\n",
                static_cast<int>(esp_reset_reason()), sessionId_.c_str(),
                static_cast<unsigned>(ESP.getFreeHeap()));
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed. Web assets will not load.");
  }

  server_.on("/", [this]() { handleRoot(); });
  server_.on("/api/sensors", [this]() { handleApi(); });
  server_.begin();

  Serial.println("Web server started on port 80");
}

void WebServerManager::update(const Bmp280Manager& sensorManager) {
  sensorManager_ = &sensorManager;
  server_.handleClient();
}

void WebServerManager::handleRoot() {
  File file = LittleFS.open("/index.html", "r");
  if (file) {
    server_.streamFile(file, "text/html");
    file.close();
    return;
  }

  server_.send(503, "text/plain", "AeroChamber web UI not found. Upload /data/index.html with uploadfs.");
}

void WebServerManager::handleApi() {
  if (sensorManager_ == nullptr) {
    server_.send(503, "text/plain", "Sensor manager unavailable");
    return;
  }

  const bool hasCursor = server_.hasArg("after");
  if (hasCursor != server_.hasArg("session")) {
    server_.send(400, "text/plain", "after and session must be supplied together");
    return;
  }
  uint32_t cursor = 0;
  if (hasCursor) {
    const String value = server_.arg("after");
    if (value.isEmpty() || value.length() > 10) {
      server_.send(400, "text/plain", "Invalid sample cursor");
      return;
    }
    uint64_t parsed = 0;
    for (size_t i = 0; i < value.length(); ++i) {
      if (value[i] < '0' || value[i] > '9') {
        server_.send(400, "text/plain", "Invalid sample cursor");
        return;
      }
      parsed = parsed * 10 + (value[i] - '0');
    }
    if (parsed > UINT32_MAX) {
      server_.send(400, "text/plain", "Invalid sample cursor");
      return;
    }
    cursor = static_cast<uint32_t>(parsed);
  }

  const bool sessionChanged = hasCursor && server_.arg("session") != sessionId_;
  const auto page = sensorManager_->historyPage(hasCursor && !sessionChanged, cursor);
  if (page.invalidCursor) {
    server_.send(400, "text/plain", "Sample cursor is ahead of history");
    return;
  }
  JsonDocument json;
  json["session"] = sessionId_;
  json["sessionChanged"] = sessionChanged;
  json["uptimeMs"] = millis();
  json["lost"] = page.lost;
  json["hasMore"] = page.hasMore;
  json["overwritten"] = page.overwritten;
  json["freeHeap"] = ESP.getFreeHeap();
  json["minFreeHeap"] = ESP.getMinFreeHeap();
  json["clients"] = WiFi.softAPgetStationNum();
  if (page.hasRecords) {
    json["oldest"] = page.oldest;
    json["newest"] = page.newest;
  }
  JsonArray samples = json["samples"].to<JsonArray>();

    for (size_t i = 0; i < page.count; ++i) {
      const auto& record = page.records[i];
      JsonObject item = samples.add<JsonObject>();
      item["sampleNumber"] = record.sampleNumber;
      item["timestampMs"] = record.timestampMs;
      item["pressure1Pa"] = record.sensors[0].pressurePa;
      item["temperature1C"] = record.sensors[0].temperatureC;
      item["pressure2Pa"] = record.sensors[1].pressurePa;
      item["temperature2C"] = record.sensors[1].temperatureC;
      item["valid1"] = record.sensors[0].valid;
      item["valid2"] = record.sensors[1].valid;
  }

  if (json.overflowed()) {
    server_.send(503, "text/plain", "Insufficient memory for sensor response");
    return;
  }
  String response;
  if (!response.reserve(measureJson(json) + 1)) {
    server_.send(503, "text/plain", "Insufficient memory for sensor response");
    return;
  }
  serializeJson(json, response);
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(200, "application/json", response);
}

}  // namespace aerochamber
