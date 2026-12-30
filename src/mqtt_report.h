#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <MQTT.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <sys/time.h>

#include "indoor_page.h"
#include "isrg_root_x1.h"
#include "secrets.h"  // MQTT_HOST, MQTT_USER, MQTT_PASS (git-ignored)

// Reports the indoor climate to a HiveMQ Cloud broker over TLS, in a task of its own.
// Same topics and payload as ESP32C3_LCD_LED_matrix_AHT10 (usermods/mqtt_report); the
// board's full MAC address, lower case without colons, is its fixed ID:
//   nodes/<mac>/data     retained, QoS 1, every MQTT_INTERVAL_MS:
//     {"ts":"2026-12-29T09:15:00.000Z",
//      "fs":{"temperature":17.9,"humidity":51,"human_detected":null},
//      "node":{"ssid":"...","bssid":"...","ip":"...","rssi":-62}}
//   nodes/<mac>/status   "online" / "offline", retained; the broker itself sends "offline"
//                        when the board goes silent.
// ts is UTC. A reading that isn't there is null; human_detected always is, as this board
// has no presence sensor. "node" is sent once: with the first report after a start, and
// again after the access point or the IP address changed.

static const int MQTT_BROKER_PORT = 8883;
static const unsigned long MQTT_INTERVAL_MS = 300000;
static const unsigned long MQTT_RETRY_MS = 30000;     // between two attempts to connect
static const unsigned long MQTT_SETTLE_MS = 15000;    // after a start, wait this long for the AHT10
static const uint32_t MQTT_MIN_HEAP = 90000;  // ~45 kB for this connection, ~45 kB for net_task's
static const int MQTT_KEEPALIVE_S = 60;
static const int MQTT_REPLY_MS = 10000;  // the broker's time to answer

static String mqttPlace() {
  return WiFi.SSID() + '|' + WiFi.BSSIDstr() + '|' + WiFi.localIP().toString();
}

static String mqttPayload(bool withPlace) {
  JsonDocument doc;
  struct timeval tv;
  struct tm t;
  gettimeofday(&tv, nullptr);
  gmtime_r(&tv.tv_sec, &t);
  char ts[32], ms[8];
  strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", &t);
  snprintf(ms, sizeof(ms), ".%03dZ", int(tv.tv_usec / 1000));
  doc["ts"] = String(ts) + ms;
  JsonObject fs = doc["fs"].to<JsonObject>();
  if (indoorValid) {
    fs["temperature"] = serialized(String(indoorTempC, 1));
    fs["humidity"] = int(lroundf(indoorHumidity));
  } else {
    fs["temperature"] = nullptr;
    fs["humidity"] = nullptr;
  }
  fs["human_detected"] = nullptr;
  if (withPlace) {
    JsonObject node = doc["node"].to<JsonObject>();
    node["ssid"] = WiFi.SSID();
    node["bssid"] = WiFi.BSSIDstr();
    node["ip"] = WiFi.localIP().toString();
    node["rssi"] = WiFi.RSSI();
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static void mqttTask(void *) {
  static WiFiClientSecure tls;
  static MQTTClient mqtt(64, 640);
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  mac.toLowerCase();
  const String clientId = "node-" + mac;
  const String dataTopic = "nodes/" + mac + "/data", statusTopic = "nodes/" + mac + "/status";
  tls.setCACert(ISRG_ROOT_X1);
  tls.setHandshakeTimeout(15);
  mqtt.begin(MQTT_HOST, MQTT_BROKER_PORT, tls);
  mqtt.setOptions(MQTT_KEEPALIVE_S, true, MQTT_REPLY_MS);
  mqtt.setWill(statusTopic.c_str(), "offline", true, 1);
  Serial.printf("MQTT: topic %s\n", dataTopic.c_str());

  String placeSent;  // ssid|bssid|ip the broker has confirmed
  bool up = false, due = true, tried = false;
  unsigned long lastTry = 0, lastSend = 0, lastPlaceCheck = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    struct tm t;
    if (WiFi.status() != WL_CONNECTED || !mqtt.connected()) {
      if (up) {
        up = false;
        Serial.printf("MQTT: connection lost (error %d)\n", int(mqtt.lastError()));
        tls.stop();
      }
      if (WiFi.status() != WL_CONNECTED || !getLocalTime(&t, 0)) continue;
      if (tried && millis() - lastTry < MQTT_RETRY_MS) continue;
      tried = true;
      lastTry = millis();
      if (ESP.getFreeHeap() < MQTT_MIN_HEAP) {
        Serial.printf("MQTT: only %u bytes free, waiting\n", unsigned(ESP.getFreeHeap()));
        continue;
      }
      if (!mqtt.connect(clientId.c_str(), MQTT_USER, MQTT_PASS)) {
        char why[80] = "";
        const int code = tls.lastError(why, sizeof(why));
        Serial.printf("MQTT: connecting FAILED (error %d, broker's answer %d, TLS %d %s)\n",
                      int(mqtt.lastError()), int(mqtt.returnCode()), code, why);
        tls.stop();
        continue;
      }
      mqtt.publish(statusTopic.c_str(), "online", true, 1);
      up = due = true;
      Serial.printf("MQTT: connected, free heap %u (largest block %u), stack left %u\n",
                    unsigned(ESP.getFreeHeap()), unsigned(ESP.getMaxAllocHeap()),
                    unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    }
    if (!mqtt.loop()) continue;
    if (millis() - lastPlaceCheck >= 5000) {
      lastPlaceCheck = millis();
      if (mqttPlace() != placeSent) due = true;
    }
    if (!due && millis() - lastSend < MQTT_INTERVAL_MS) continue;
    if (!indoorValid && millis() < MQTT_SETTLE_MS) continue;
    const String place = mqttPlace();
    const String payload = mqttPayload(place != placeSent);
    if (!mqtt.publish(dataTopic, payload, true, 1)) {  // waits for the broker's confirmation
      Serial.printf("MQTT: report FAILED (error %d)\n", int(mqtt.lastError()));
      due = true;  // a fresh one, once connected again
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    placeSent = place;
    due = false;
    lastSend = millis();
    Serial.printf("MQTT: reported, free heap %u (lowest %u)\n", unsigned(ESP.getFreeHeap()),
                  unsigned(ESP.getMinFreeHeap()));
  }
}

// Call once from setup(), after wifiBegin(). Without a broker in secrets.h it does nothing.
inline void mqttBegin() {
  if (MQTT_HOST[0]) xTaskCreate(mqttTask, "mqtt", 10240, nullptr, 1, nullptr);
}
