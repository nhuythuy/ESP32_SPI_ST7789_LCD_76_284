#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoJson.h>
#include <time.h>
#include <math.h>

#include "ui.h"
#include "net_task.h"

// Weather page (Open-Meteo -- free, no API key): current outside temperature, the
// next rain/snow within the 2-day window (or the current sky when it stays dry),
// and the next sunrise and sunset, earliest first. The blocking HTTPS GET runs in
// the background task (net_task.h); the page only reads cached values.

// Location -- Trondheim, Norway. All of Norway is Europe/Oslo, so this still
// matches the clock's timezone; the timezone= parameter below stays as-is. If
// you move to a different tz, keep timezone= in sync so the hourly forecast
// lines up with the local clock.
#define WEATHER_LAT "63.4305"
#define WEATHER_LON "10.3951"

static const char *WEATHER_URL =
    "https://api.open-meteo.com/v1/forecast?latitude=" WEATHER_LAT
    "&longitude=" WEATHER_LON
    "&current=temperature_2m"
    "&daily=sunrise,sunset&hourly=precipitation,snowfall,cloud_cover"
    "&timezone=Europe%2FOslo&forecast_days=2";  // 2 days: need tomorrow's sun times

static const unsigned long WEATHER_FETCH_MS = 15UL * 60UL * 1000UL;  // 15 min

static const float WEATHER_RAIN_TH = 0.1f;  // mm/h below which it's "dry"
static const float WEATHER_SNOW_TH = 0.1f;  // cm/h below which it's "dry"
static const int WEATHER_CLOUDY_PCT = 50;   // >= this cloud cover -> "Cloudy"

enum WeatherKind { WX_NONE = 0, WX_RAIN, WX_SNOW, WX_SUNNY, WX_CLOUDY };

// Shared with render. Written by the background task; scalars only (atomic on
// this 32-bit core), and weatherValid is set last so the reader never sees a
// half-updated set. Once valid, last-known values persist even if a refresh fails.
static volatile bool weatherValid = false;
static volatile int weatherSunriseTodayMin = 0;     // minutes since local midnight
static volatile int weatherSunsetTodayMin = 0;
static volatile int weatherSunriseTomorrowMin = 0;
static volatile int weatherSunsetTomorrowMin = 0;
static volatile int weatherKind = WX_NONE;
static volatile int weatherHour = 0;         // clock hour (0-23) of the next precip
static volatile bool weatherNextDay = false; // that precip falls on tomorrow
static volatile float weatherTempC = 0;      // current outside temperature (deg C)

// Hourly cloud cover (%) for the aurora page; index 0 is weatherCloudBase.
static volatile uint8_t weatherCloud[48];
static volatile time_t weatherCloudBase = 0;  // local midnight; 0 = no data yet

// Forecast cloud cover at time t, or -1 when unknown.
inline int weatherCloudAt(time_t t) {
  const time_t base = weatherCloudBase;
  if (!base || t < base) return -1;
  const long h = (t - base) / 3600;
  return h < 48 ? weatherCloud[h] : -1;
}

// Minutes-since-midnight from an ISO datetime like "2026-08-07T04:39".
static int isoTimeToMinutes(const char *iso) {
  const char *t = strchr(iso, 'T');
  if (!t) return 0;
  return atoi(t + 1) * 60 + atoi(t + 4);
}

// One blocking HTTPS fetch + parse. Runs only inside the background task.
static bool weatherFetch() {
  if (WiFi.status() != WL_CONNECTED) return false;

  struct tm nowTm;
  if (!getLocalTime(&nowTm, 0)) return false;  // need the clock to know "next"

  Serial.print(F("WX: fetching (free heap "));
  Serial.print(ESP.getFreeHeap());
  Serial.println(F(")"));

  bool ok = false;
  String body;
  if (httpsGet(WEATHER_URL, body)) {
    JsonDocument filter;
    filter["current"]["temperature_2m"] = true;
    filter["daily"]["sunrise"] = true;
    filter["daily"]["sunset"] = true;
    filter["hourly"]["precipitation"] = true;
    filter["hourly"]["snowfall"] = true;
    filter["hourly"]["cloud_cover"] = true;

    JsonDocument doc;
    DeserializationError err =
        deserializeJson(doc, body, DeserializationOption::Filter(filter));
    if (err) {
      Serial.print(F("WX: JSON error: "));
      Serial.println(err.c_str());
    } else {
      const char *sr0 = doc["daily"]["sunrise"][0] | "";
      const char *ss0 = doc["daily"]["sunset"][0] | "";
      const char *sr1 = doc["daily"]["sunrise"][1] | "";  // tomorrow (forecast_days=2)
      const char *ss1 = doc["daily"]["sunset"][1] | "";
      JsonArray precip = doc["hourly"]["precipitation"];
      JsonArray snow = doc["hourly"]["snowfall"];
      JsonArray cloud = doc["hourly"]["cloud_cover"];

      if (sr0[0] && ss0[0] && !precip.isNull()) {
        weatherTempC = doc["current"]["temperature_2m"] | (float)NAN;

        weatherSunriseTodayMin = isoTimeToMinutes(sr0);
        weatherSunsetTodayMin = isoTimeToMinutes(ss0);
        // Tomorrow's pair; fall back to today's if the API omitted day 2.
        weatherSunriseTomorrowMin = sr1[0] ? isoTimeToMinutes(sr1) : weatherSunriseTodayMin;
        weatherSunsetTomorrowMin = ss1[0] ? isoTimeToMinutes(ss1) : weatherSunsetTodayMin;

        // Soonest precipitation from the current hour through the end of the
        // 2-day window (hourly index i == hours from midnight today, since the
        // API is queried in local time; i >= 24 means tomorrow).
        int kind = WX_NONE, idx = 0;
        for (int i = nowTm.tm_hour; i < (int)precip.size(); i++) {
          if ((snow[i] | 0.0f) >= WEATHER_SNOW_TH) { kind = WX_SNOW; idx = i; break; }
          if ((precip[i] | 0.0f) >= WEATHER_RAIN_TH) { kind = WX_RAIN; idx = i; break; }
        }
        if (kind == WX_NONE) {  // nothing forecast at all -> current sky
          kind = ((cloud[nowTm.tm_hour] | 0) >= WEATHER_CLOUDY_PCT) ? WX_CLOUDY : WX_SUNNY;
        }

        for (int i = 0; i < 48; i++) weatherCloud[i] = cloud[i] | 0;
        struct tm midnight = nowTm;
        midnight.tm_hour = midnight.tm_min = midnight.tm_sec = 0;
        midnight.tm_isdst = -1;
        weatherCloudBase = mktime(&midnight);

        weatherKind = kind;
        weatherHour = idx % 24;       // wall-clock hour
        weatherNextDay = (idx >= 24); // tomorrow?
        weatherValid = true;  // publish last
        ok = true;
        Serial.print(F("WX: temp=")); Serial.print(weatherTempC);
        Serial.print(F(" rise=")); Serial.print(weatherSunriseTodayMin);
        Serial.print(F(" set=")); Serial.print(weatherSunsetTodayMin);
        Serial.print(F(" kind=")); Serial.print(kind);
        Serial.print(F(" nextHour=")); Serial.print(weatherHour);
        Serial.print(F(" nextDay=")); Serial.println(weatherNextDay);
      }
    }
  }
  return ok;
}

// Page: temperature left, forecast right, sun times along the bottom.
inline void renderWeatherPage() {
  if (!weatherValid) {
    uiMessage("Weather", "waiting for data");
    return;
  }

  // Temperature: cyan at or below freezing, amber when hot.
  const float temp = weatherTempC;
  char num[10];
  uint16_t color = COL_TEXT;
  if (isnan(temp)) {
    snprintf(num, sizeof(num), "--");
  } else {
    // No decimal from -10 down: "-22.8" would run into the forecast column.
    snprintf(num, sizeof(num), temp <= -9.95f ? "%.0f" : "%.1f", temp);
    if (temp <= 0.0f) color = COL_ACCENT;
    else if (temp >= 25.0f) color = COL_WARN;
  }
  // The degree sign is not in these fonts, so it is drawn as a ring.
  int16_t x = MARGIN_X + uiText(num, MARGIN_X, HEAD_Y, color, FONT_BIG) + 5;
  canvas.drawCircle(x + 3, 11, 3, color);
  canvas.drawCircle(x + 3, 11, 2, color);
  uiText("C", x + 9, 16, color, FONT_VALUE);

  // Forecast: what, then when ("+1" = tomorrow).
  const char *what = "--";
  uint16_t whatColor = COL_LABEL;
  char when[16] = "dry";
  switch (weatherKind) {
    case WX_RAIN:   what = "Rain";   whatColor = COL_RAIN; break;
    case WX_SNOW:   what = "Snow";   whatColor = COL_TEXT; break;
    case WX_CLOUDY: what = "Cloudy"; break;
    case WX_SUNNY:  what = "Sunny";  whatColor = COL_WARN; break;
  }
  if (weatherKind == WX_RAIN || weatherKind == WX_SNOW) {
    snprintf(when, sizeof(when), "%02d:00%s", int(weatherHour), weatherNextDay ? " +1" : "");
  }
  uiText(what, SIDE_X, 14, whatColor, FONT_VALUE);
  uiText(when, SIDE_X, 38, COL_TEXT, FONT_SMALL);

  // Next sunrise and next sunset, earliest first.
  int nowMin = 0;
  struct tm t;
  if (getLocalTime(&t, 0)) nowMin = t.tm_hour * 60 + t.tm_min;
  const bool beforeRise = nowMin < weatherSunriseTodayMin;
  const bool beforeSet = nowMin < weatherSunsetTodayMin;
  const int rise = beforeRise ? weatherSunriseTodayMin : weatherSunriseTomorrowMin;
  const int set = beforeSet ? weatherSunsetTodayMin : weatherSunsetTomorrowMin;
  const bool riseFirst = beforeRise || !beforeSet;

  canvas.drawFastHLine(MARGIN_X, 53, SCR_W - 2 * MARGIN_X, COL_HAIRLINE);
  for (int i = 0; i < 2; i++) {
    const bool isRise = (i == 0) == riseFirst;
    const int m = isRise ? rise : set;
    char hhmm[12];
    snprintf(hhmm, sizeof(hhmm), "%02d:%02d", m / 60, m % 60);
    const int16_t x0 = i ? 150 : MARGIN_X;
    uiText(isRise ? "Sunrise" : "Sunset", x0, 65, COL_LABEL, FONT_SMALL);
    uiText(hhmm, x0 + 72, 65, COL_TEXT, FONT_SMALL);
  }
}

// Widest realistic values, for checking the layout (serial key 'd', alternating
// cold/snow and warm/cloudy). The next fetch, or a reset, restores the real ones.
inline void weatherDemo() {
  static bool cold = false;
  cold = !cold;
  weatherTempC = cold ? -22.8f : 28.8f;
  weatherKind = cold ? WX_SNOW : WX_CLOUDY;
  weatherHour = 20;
  weatherNextDay = true;
  if (!weatherValid) {
    weatherSunriseTodayMin = weatherSunriseTomorrowMin = 10 * 60;
    weatherSunsetTodayMin = weatherSunsetTomorrowMin = 14 * 60 + 38;
  }
  weatherValid = true;
}
