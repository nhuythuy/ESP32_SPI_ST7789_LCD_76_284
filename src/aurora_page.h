#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>
#include <time.h>

#include "ui.h"
#include "net_task.h"
#include "weather_page.h"  // location and hourly cloud cover

// Aurora page: NOAA's 3-day forecast of the planetary K index (0-9, in 3-hour slots,
// ~7 kB of JSON, no key). The headline is the highest Kp in the dark hours of the
// next 24 h, with a verdict for Trondheim, when it peaks and how cloudy it is then.
// NOAA's Ovation map would give a local probability but is 920 kB: too big here.

static const char *AURORA_URL =
    "https://services.swpc.noaa.gov/products/noaa-planetary-k-index-forecast.json";
static const unsigned long AURORA_FETCH_MS = 30UL * 60UL * 1000UL;

// Kp needed at Trondheim (~60 deg geomagnetic latitude). Rules of thumb, not a
// published threshold: raise or lower them to match what you actually see.
static const float KP_POSSIBLE = 2.0f;  // low in the north
static const float KP_LIKELY = 3.5f;
static const float KP_STRONG = 5.0f;    // NOAA's G1 storm level
static const float AURORA_DARK_DEG = -9.0f;  // sun this far below the horizon = dark

static const time_t KP_SLOT_S = 3 * 3600;
struct KpSlot { time_t start; float kp; };
static const size_t KP_MAX = 40;
static KpSlot kpSlots[KP_MAX];
static size_t kpCount = 0;
static portMUX_TYPE kpMux = portMUX_INITIALIZER_UNLOCKED;  // task writes, page reads

// Epoch seconds of a UTC date and hour.
static time_t utcEpoch(int y, int m, int d, int hour) {
  y -= m <= 2;
  const long era = y / 400;
  const long yoe = y - era * 400;
  const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return time_t(era * 146097 + doe - 719468) * 86400 + hour * 3600;
}

// Height of the sun in degrees (good to a fraction of a degree).
static float sunElevation(time_t t) {
  static const double R = M_PI / 180;
  const double lat = atof(WEATHER_LAT) * R, lon = atof(WEATHER_LON);
  const double d = (double(t) - 946728000.0) / 86400.0;  // days since J2000
  const double g = (357.529 + 0.98560028 * d) * R;
  const double L = (280.459 + 0.98564736 * d + 1.915 * sin(g) + 0.020 * sin(2 * g)) * R;
  const double tilt = 23.439 * R;
  const double dec = asin(sin(tilt) * sin(L));
  const double ra = atan2(cos(tilt) * sin(L), cos(L));
  const double sidereal = fmod(18.697374558 + 24.06570982441908 * d, 24.0) * 15.0;
  const double hourAngle = (sidereal + lon) * R - ra;
  return asin(sin(lat) * sin(dec) + cos(lat) * cos(dec) * cos(hourAngle)) / R;
}

static bool auroraFetch() {
  String body;
  if (!httpsGet(AURORA_URL, body)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    Serial.println(F("AUR: bad JSON"));
    return false;
  }
  static KpSlot fresh[KP_MAX];
  size_t n = 0;
  const time_t now = time(nullptr);
  for (JsonObject o : doc.as<JsonArray>()) {
    int y, m, d, h;
    const char *tag = o["time_tag"] | "";
    if (n == KP_MAX || o["kp"].isNull() || sscanf(tag, "%d-%d-%dT%d", &y, &m, &d, &h) != 4) continue;
    const time_t start = utcEpoch(y, m, d, h);
    if (start + KP_SLOT_S > now) fresh[n++] = {start, o["kp"].as<float>()};
  }
  if (!n) return false;
  portENTER_CRITICAL(&kpMux);
  memcpy(kpSlots, fresh, sizeof(fresh));
  kpCount = n;
  portEXIT_CRITICAL(&kpMux);
  return true;
}

static const int AURORA_BARS = 8;  // 24 h of 3-hour slots
struct AuroraSummary {
  bool valid;
  bool anyDark;
  float kp;       // highest in the dark hours (or of all, if it never gets dark)
  time_t start;   // the slot it falls in
  int cloud;      // least cloud in that slot's dark hours, -1 = unknown
  int bars;
  KpSlot bar[AURORA_BARS];
  bool barDark[AURORA_BARS];
};

static AuroraSummary auroraSummarise() {
  KpSlot slots[KP_MAX];
  portENTER_CRITICAL(&kpMux);
  const size_t n = kpCount;
  memcpy(slots, kpSlots, sizeof(slots));
  portEXIT_CRITICAL(&kpMux);

  AuroraSummary s = {};
  s.kp = -1;
  const time_t now = time(nullptr);
  for (size_t i = 0; i < n && s.bars < AURORA_BARS; i++) {
    if (slots[i].start + KP_SLOT_S <= now) continue;  // over since the last fetch
    bool dark = false;
    int cloud = -1;
    for (time_t t = max(now, slots[i].start); t < slots[i].start + KP_SLOT_S; t += 1800) {
      if (sunElevation(t) > AURORA_DARK_DEG) continue;
      dark = true;
      const int c = weatherCloudAt(t);
      if (c >= 0 && (cloud < 0 || c < cloud)) cloud = c;
    }
    s.bar[s.bars] = slots[i];
    s.barDark[s.bars++] = dark;
    if (s.anyDark && !dark) continue;
    const bool better = (dark && !s.anyDark) || slots[i].kp > s.kp ||
                        (slots[i].kp == s.kp && cloud >= 0 && cloud < s.cloud);
    if (better) {
      s.kp = slots[i].kp;
      s.start = slots[i].start;
      s.cloud = cloud;
    }
    s.anyDark |= dark;
  }
  s.valid = s.bars > 0;
  return s;
}

static uint16_t kpColor(float kp) {
  if (kp >= KP_STRONG) return 0xF81F;  // magenta
  if (kp >= KP_LIKELY) return COL_OK;
  if (kp >= KP_POSSIBLE) return COL_ACCENT;
  return COL_LABEL;
}

inline void renderAuroraPage() {
  static AuroraSummary s = {};
  static unsigned long summarisedMs = 0;
  if (!s.valid || millis() - summarisedMs > 30000) {
    s = auroraSummarise();
    summarisedMs = millis();
  }
  if (!s.valid) {
    uiMessage("Aurora", "waiting for data");
    return;
  }

  char buf[24];
  snprintf(buf, sizeof(buf), "%.1f", s.kp);
  uiText(buf, MARGIN_X, HEAD_Y, s.kp < KP_POSSIBLE ? COL_TEXT : kpColor(s.kp), FONT_BIG);
  uiText("Aurora Kp", MARGIN_X, 65, COL_LABEL, FONT_SMALL);

  const int16_t x = 118;
  const char *verdict = !s.anyDark           ? "Too light"
                        : s.kp >= KP_STRONG   ? "Strong!"
                        : s.kp >= KP_LIKELY   ? "Likely"
                        : s.kp >= KP_POSSIBLE ? "Possible"
                                              : "Unlikely";
  uiText(verdict, x, 12, s.anyDark ? kpColor(s.kp) : COL_WARN, FONT_VALUE);

  struct tm a, b;
  const time_t end = s.start + KP_SLOT_S;
  localtime_r(&s.start, &a);
  localtime_r(&end, &b);
  snprintf(buf, sizeof(buf), "%02d-%02d", a.tm_hour, b.tm_hour);
  const int16_t w = uiText(buf, x, 32, COL_TEXT, FONT_SMALL);
  if (s.cloud >= 0) {
    snprintf(buf, sizeof(buf), "cloud %d%%", s.cloud);
    uiText(buf, x + w + 9, 32, s.cloud >= 70 ? COL_WARN : COL_LABEL, FONT_SMALL);
  }

  // The next 24 h, one bar per 3 h, full height = Kp 6. Dark hours are coloured;
  // daylight ones, when nothing can be seen, are only outlined.
  const int16_t base = 73, full = 29;
  for (int i = 0; i < s.bars; i++) {
    const int16_t h = constrain(int(s.bar[i].kp / 6.0f * full + 0.5f), 2, int(full));
    const int16_t bx = x + i * 17;
    if (s.barDark[i]) canvas.fillRect(bx, base - h, 14, h, s.bar[i].kp < KP_POSSIBLE ? COL_TEXT : kpColor(s.bar[i].kp));
    else canvas.drawRect(bx, base - h, 14, h, COL_LABEL);
  }
}
