#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

// One background task does all the blocking HTTPS fetches, one after another: a TLS
// connection needs ~45 kB of heap, so they must not overlap. (mqtt_report.h keeps one
// more open all the time, in its own task.)

struct NetJob {
  const char *name;
  bool (*fetch)();  // true = got new data
  unsigned long intervalMs;
};

static const unsigned long NET_RETRY_MS = 15000;  // after a failure

inline bool httpsGet(const char *url, String &body) {
  WiFiClientSecure client;
  client.setInsecure();  // public data, hobby use: certificate not checked
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  const int code = http.GET();
  if (code == HTTP_CODE_OK) body = http.getString();
  else Serial.printf("NET: GET failed, code=%d\n", code);
  http.end();
  return code == HTTP_CODE_OK && body.length() > 0;
}

static const NetJob *netJobs = nullptr;
static size_t netJobCount = 0;

static void netTask(void *) {
  static unsigned long nextMs[8] = {0};
  bool ready = false;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    struct tm t;
    if (WiFi.status() != WL_CONNECTED || !getLocalTime(&t, 0)) continue;
    for (size_t i = 0; i < netJobCount; i++) {
      if (long(millis() - nextMs[i]) < 0) continue;
      const bool ok = netJobs[i].fetch();
      nextMs[i] = millis() + (ok ? netJobs[i].intervalMs : NET_RETRY_MS);
      Serial.printf("NET: %s %s, free heap %u (lowest %u), stack left %u\n", netJobs[i].name,
                    ok ? "ok" : "FAILED", unsigned(ESP.getFreeHeap()),
                    unsigned(ESP.getMinFreeHeap()), unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    }
    if (!ready) {
      ready = true;
      Serial.println("NET: ready");
    }
  }
}

// `jobs` must stay alive; at most 8.
inline void netBegin(const NetJob *jobs, size_t count) {
  netJobs = jobs;
  netJobCount = count;
  xTaskCreate(netTask, "net", 12288, nullptr, 1, nullptr);
}
