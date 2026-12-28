#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "ui.h"
#include "wifi_manager.h"  // which access point is being tried

// Clock page: shows an NTP-synced date + time. Owns its NTP/time-zone setup.

// NTP configuration.
// TZ string for Europe/Oslo: CET (UTC+1) with CEST (UTC+2) DST, switching on
// the last Sunday of March and October. This lets the C library handle DST for
// us so the displayed time is always correct local time.
static const char *TZ_INFO = "CET-1CEST,M3.5.0,M10.5.0/3";
static const char *NTP_1 = "pool.ntp.org";
static const char *NTP_2 = "time.nist.gov";

// Start NTP once, the first time WiFi comes up. Time then keeps running on the
// ESP32's internal RTC even if WiFi later drops. Call every loop from main.
inline void clockUpdate() {
  static bool ntpStarted = false;
  if (!ntpStarted && WiFi.status() == WL_CONNECTED) {
    configTzTime(TZ_INFO, NTP_1, NTP_2);
    ntpStarted = true;
    Serial.print(F("WiFi connected, IP: "));
    Serial.println(WiFi.localIP());
  }
}

// Night mode: only the time, in a warm orange without blue. The colour is bright on
// purpose: the backlight does the dimming (BACKLIGHT_NIGHT in main.cpp).
#define COL_NIGHT 0xFB80
inline void renderNightPage() {
  char hhmm[6] = "--:--";
  struct tm t;
  if (getLocalTime(&t, 0)) strftime(hhmm, sizeof(hhmm), "%H:%M", &t);
  uiText(hhmm, SCR_W / 2, SCR_H / 2, COL_NIGHT, FONT_BIG, lgfx::middle_center);
}

// Page: big HH:MM on the left, weekday/date on the right, and the seconds as a bar
// that fills once a minute.
inline void renderClockPage() {
  struct tm t;
  if (!getLocalTime(&t, 0)) {  // 0 ms: check once, don't block
    if (WiFi.status() != WL_CONNECTED) uiMessage("Connecting WiFi", WIFI_APS[wifiIdx].ssid);
    else uiMessage("Syncing clock", "waiting for NTP");
    return;
  }

  char hhmm[6], day[8], date[12], year[8];
  strftime(hhmm, sizeof(hhmm), "%H:%M", &t);
  strftime(day, sizeof(day), "%a", &t);
  strftime(date, sizeof(date), "%d %b", &t);
  strftime(year, sizeof(year), "%Y", &t);

  uiText(hhmm, MARGIN_X, HEAD_Y + 3, COL_TEXT, FONT_BIG);
  uiText(day, SIDE_X, 13, COL_ACCENT, FONT_VALUE);
  uiText(date, SIDE_X, 35, COL_TEXT, FONT_VALUE);
  uiText(year, SIDE_X, 55, COL_LABEL, FONT_SMALL);

  const int16_t w = SCR_W - 2 * MARGIN_X - 6;  // clear of the page dots
  canvas.drawRect(MARGIN_X, 67, w, 6, COL_HAIRLINE);
  canvas.fillRect(MARGIN_X + 1, 68, (w - 2) * min(t.tm_sec, 59) / 59, 4, COL_ACCENT);
}
