#pragma once
#include <Arduino.h>
#include <math.h>
#include <sys/time.h>
#include <time.h>

#include "ui.h"

// Fireworks: a page of its own all year, and the New Year show. On 31 December from
// 23:59:50 the last ten seconds are counted down, then a minute of fireworks, with the
// new year over them for the first ten seconds. Ported from the new_year usermod of
// ESP32C3_LCD_LED_matrix_AHT10, rescaled from 8 rows to 76.

static const uint32_t BURST_COLORS[] = {0xFF2800, 0xFFAA00, 0x00FF28, 0x2080FF,
                                        0xFF00C8, 0x00E6E6, 0xFFFFFF, 0xFF5A00};
static const uint32_t ROCKET_COLOR = 0xFFC878;

// Pixels and seconds; y grows downwards.
static const float FW_GRAVITY = 38.0f;
static const float FW_DRAG = 1.6f;  // share of a spark's speed lost per second

struct Spark {
  float x, y, vx, vy, burstY;
  uint16_t age, life;  // ms; life 0 = free
  uint32_t color;
  bool rocket;
};
static Spark sparks[200];

static float rnd01() { return random(10000) / 10000.0f; }

static Spark *freeSpark() {
  for (Spark &s : sparks)
    if (!s.life) return &s;
  return nullptr;
}

static void launchRocket() {
  Spark *r = freeSpark();
  if (!r) return;
  *r = {25 + rnd01() * (SCR_W - 60), float(SCR_H), (rnd01() - 0.5f) * 16, -85 - 30 * rnd01(),
        12 + rnd01() * 24, 0, 3000, ROCKET_COLOR, true};
}

static void burst(float x, float y) {
  const uint32_t c1 = BURST_COLORS[random(8)];
  const uint32_t c2 = random(100) < 40 ? BURST_COLORS[random(8)] : c1;
  const int n = 26 + random(14);
  const float speed = 45 + 30 * rnd01(), turn = rnd01() * 6.2832f;
  for (int i = 0; i < n; i++) {
    Spark *s = freeSpark();
    if (!s) return;
    const float a = turn + 6.2832f * i / n + (rnd01() - 0.5f) * 0.3f;
    const float v = speed * (0.45f + 0.55f * rnd01());
    *s = {x, y, cosf(a) * v, sinf(a) * v, 0, 0, uint16_t(900 + random(800)), i & 1 ? c2 : c1, false};
  }
}

static uint16_t dimmed(uint32_t rgb, float f) {
  return lcd.color565((rgb >> 16 & 255) * f, (rgb >> 8 & 255) * f, (rgb & 255) * f);
}

static void drawFireworks(bool finale) {
  static uint32_t lastMs = 0, nextLaunchMs = 0;
  const uint32_t now = millis();
  if (now - lastMs > 3000) {  // the page has just come up: clear sky, rocket at once
    for (Spark &s : sparks) s.life = 0;
    lastMs = nextLaunchMs = now;
  }
  const uint32_t dms = min(now - lastMs, uint32_t(100));
  const float dt = dms / 1000.0f;
  lastMs = now;
  if (int32_t(now - nextLaunchMs) >= 0) {
    launchRocket();
    nextLaunchMs = now + (finale ? 150 + random(250) : 350 + random(750));
  }

  for (Spark &s : sparks) {
    if (!s.life) continue;
    s.age += dms;
    if (s.age >= s.life) {
      s.life = 0;
      continue;
    }
    if (!s.rocket) {
      s.vy += FW_GRAVITY * dt;
      s.vx *= 1 - FW_DRAG * dt;
      s.vy *= 1 - FW_DRAG * dt;
    }
    s.x += s.vx * dt;
    s.y += s.vy * dt;
    if (s.rocket) {
      canvas.drawLine(s.x - s.vx * 0.08f, s.y - s.vy * 0.08f, s.x, s.y, dimmed(s.color, 0.35f));
      canvas.fillRect(s.x, s.y, 2, 2, dimmed(s.color, 1));
      if (s.y <= s.burstY) {
        const float x = s.x, y = s.y;
        s.life = 0;  // frees this slot, which burst() may reuse
        canvas.fillCircle(x, y, 4, TFT_WHITE);
        burst(x, y);
      }
      continue;
    }
    const float left = 1.0f - float(s.age) / s.life;
    const float f = left * (2 - left);  // stays bright, then fades fast
    canvas.drawLine(s.x - s.vx * 0.09f, s.y - s.vy * 0.09f, s.x, s.y, dimmed(s.color, f * 0.4f));
    canvas.fillRect(s.x, s.y, 2, 2, dimmed(s.color, f));
  }
}

inline void renderFireworksPage() { drawFireworks(false); }

// --- New Year show -----------------------------------------------------------
static const int32_t NY_COUNT_MS = 10000;
static const int32_t NY_YEAR_MS = 10000;
static const int32_t NY_SHOW_MS = 60000;
static const int32_t NY_FINALE_MS = 8000;

static bool nyTest = false;
static uint32_t nyTestStart = 0;

// Rehearse the show now (serial key 'y').
inline void newYearRehearse() {
  nyTest = true;
  nyTestStart = millis();
}

// Milliseconds to midnight: positive while counting down, negative during the
// fireworks, INT32_MAX when there is no show. `year` is the year being rung in.
static int32_t newYearMs(int &year) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const time_t sec = tv.tv_sec;
  struct tm t;
  localtime_r(&sec, &t);
  const int32_t dayMs = (t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec) * 1000 + tv.tv_usec / 1000;
  int32_t ms = INT32_MAX;
  year = t.tm_year + 1900;
  if (nyTest) {
    year++;
    ms = NY_COUNT_MS - int32_t(millis() - nyTestStart);
    if (ms <= -NY_SHOW_MS) nyTest = false;
  } else if (t.tm_year < 2016 - 1900) {
    return INT32_MAX;  // clock not set
  } else if (t.tm_mon == 11 && t.tm_mday == 31) {
    ms = 86400000 - dayMs;
    year++;
  } else if (t.tm_mon == 0 && t.tm_mday == 1) {
    ms = -dayMs;
  }
  return ms <= NY_COUNT_MS && ms > -NY_SHOW_MS ? ms : INT32_MAX;
}

inline bool newYearShowing() {
  int year;
  return newYearMs(year) != INT32_MAX;
}

inline void renderNewYearShow() {
  int year;
  const int32_t ms = newYearMs(year);
  if (ms == INT32_MAX) return;
  char text[8];
  if (ms > 0) {
    const int n = (ms + 999) / 1000;
    const float flare = 0.35f + 0.65f * (ms - (n - 1) * 1000) / 1000.0f;
    snprintf(text, sizeof(text), "%d", n);
    uiText(text, SCR_W / 2, 34, dimmed(n <= 3 ? 0xFF1E00 : 0xFFAA00, flare), FONT_BIG, lgfx::middle_center);
    const int16_t bar = int64_t(SCR_W) * ms / NY_COUNT_MS;
    canvas.fillRect((SCR_W - bar) / 2, SCR_H - 5, bar, 5, dimmed(0xFFAA00, 0.6f));
    return;
  }
  drawFireworks(ms < NY_FINALE_MS - NY_SHOW_MS);
  if (ms > -NY_YEAR_MS) {
    snprintf(text, sizeof(text), "%d", year);
    for (int dy = -2; dy <= 2; dy += 2)  // black outline, so sparks don't blur the digits
      for (int dx = -2; dx <= 2; dx += 2)
        uiText(text, SCR_W / 2 + dx, 38 + dy, TFT_BLACK, FONT_BIG, lgfx::middle_center);
    uiText(text, SCR_W / 2, 38, dimmed(0xFFBE28, 1), FONT_BIG, lgfx::middle_center);
  }
}
