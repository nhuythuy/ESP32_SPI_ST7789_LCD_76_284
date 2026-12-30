// Clock, weather, indoor climate (AHT10), aurora forecast, season greeting, fireworks
// and a spirit level test (ICM-20608-D) on the 2.25" 76x284 ST7789 LCD.
// Ported from ESP32_D0WD_1 and ESP32C3_LCD_LED_matrix_AHT10.
//
// BOOT button (EN is a hardware reset and cannot be used):
//   short press   stay on this page for 5 minutes (its page dot turns amber);
//                 pressed again: next page, and pages turn by themselves again
//   long press    (0.8 s, on release) rotate the display 180 degrees (remembered)
//   3 s press     night mode on or off: only a dim clock
// Night mode also follows the clock (NIGHT_START to NIGHT_END). In those hours a short
// press shows the pages for 5 minutes; a 3 s press ends night mode until the next evening.
// Serial keys (115200): 1-7 go to a page, n next page, s screenshot, d demo weather
// values, g preview other greetings, y rehearse the New Year show, z night mode.
#include <Arduino.h>

#include "ui.h"
#include "wifi_manager.h"
#include "clock_page.h"
#include "net_task.h"
#include "weather_page.h"
#include "indoor_page.h"
#include "aurora_page.h"
#include "greeting_page.h"
#include "fireworks_page.h"
#include "level_page.h"
#include "mqtt_report.h"

static const uint8_t BTN_PIN = 0;  // BOOT, active low

static const unsigned long HOLD_MS = 5UL * 60UL * 1000UL;  // short press
static const unsigned long SERIAL_HOLD_MS = 10000;         // page picked over serial
static const unsigned long RENDER_INTERVAL_MS = 33;  // the fireworks need ~30 fps
static const unsigned long DEBOUNCE_MS = 40;
static const unsigned long LONG_PRESS_MS = 800;
static const unsigned long NIGHT_PRESS_MS = 3000;
static const float BACKLIGHT_DAY = 100;  // percent
static const float BACKLIGHT_NIGHT = 1;
static const int NIGHT_START = 22 * 60;  // automatic night mode, minutes after midnight
static const int NIGHT_END = 7 * 60;     // (the same value twice = no automatic)
static const unsigned long NIGHT_PEEK_MS = 5UL * 60UL * 1000UL;  // short press at night

// To add a page, append it here with how long it stays up.
struct Page { PageRenderFn render; unsigned long showMs; };
static const Page PAGES[] = {
    {renderClockPage, 8000},    {renderWeatherPage, 6000},   {renderIndoorPage, 6000},
    {renderAuroraPage, 6000},
    {renderGreetingPage, 5000}, {renderFireworksPage, 10000},
    {renderLevelPage, 8000},
};
static const size_t PAGE_COUNT = sizeof(PAGES) / sizeof(PAGES[0]);

// Background fetches, in this order: the aurora page uses the weather's cloud cover.
static const NetJob NET_JOBS[] = {
    {"weather", weatherFetch, WEATHER_FETCH_MS},
    {"aurora", auroraFetch, AURORA_FETCH_MS},
};

static size_t currentPage = 0;
static bool held = false;  // staying on this page instead of turning
static bool nightMode = false;
static bool nightHours = false;  // the clock is between NIGHT_START and NIGHT_END
static bool nightPeek = false;   // pages shown for a moment during the night
static unsigned long nightPeekMs = 0;
static unsigned long holdStartMs = 0;
static unsigned long holdForMs = 0;
static unsigned long lastAutoSwitchMs = 0;
static unsigned long lastRenderMs = 0;

static void nextPage() {
  currentPage = (currentPage + 1) % PAGE_COUNT;
  lastAutoSwitchMs = millis();
  Serial.printf("PAGE %u\n", unsigned(currentPage + 1));
}

static void holdPage(unsigned long ms) {
  held = true;
  holdStartMs = millis();
  holdForMs = ms;
}

static void render() {
  if (nightMode) uiRenderPage(renderNightPage, 0, 0);
  else if (newYearShowing()) uiRenderPage(renderNewYearShow, 0, 0);
  else uiRenderPage(PAGES[currentPage].render, currentPage, PAGE_COUNT, held);
}

static void setNight(bool on) {
  nightPeek = false;
  if (nightMode == on) return;
  nightMode = on;
  held = false;
  // Draw the new picture first, so that the old page never shows at the wrong level.
  if (!nightMode) render();
  displayBacklight(nightMode ? BACKLIGHT_NIGHT : BACKLIGHT_DAY);
  lastAutoSwitchMs = millis();  // back on the same page, for its full time
  Serial.printf("night mode %s\n", nightMode ? "on" : "off");
}

// True during the night hours, except on New Year's Eve: the show comes first.
static bool isNight(const struct tm &t) {
  const int m = t.tm_hour * 60 + t.tm_min;
  if (t.tm_mon == 11 && t.tm_mday == 31 && m >= 12 * 60) return false;
  if (t.tm_mon == 0 && t.tm_mday == 1 && m < 5) return false;
  if (NIGHT_START <= NIGHT_END) return m >= NIGHT_START && m < NIGHT_END;
  return m >= NIGHT_START || m < NIGHT_END;
}

// Switches only when the night hours begin or end, so the button can override it.
static void nightUpdate() {
  struct tm t;
  if (!getLocalTime(&t, 0)) return;
  if (isNight(t) != nightHours) {
    nightHours = !nightHours;
    setNight(nightHours);
  } else if (nightPeek && millis() - nightPeekMs >= NIGHT_PEEK_MS) {
    setNight(true);
  }
}

static void shortPress() {
  if (nightPeek) nightPeekMs = millis();  // still in use: another 5 minutes
  if (nightMode) {
    setNight(false);
    nightPeek = nightHours;
    nightPeekMs = millis();
  } else if (held) {
    held = false;
    Serial.println(F("BTN: short, pages turn again"));
    nextPage();
  } else {
    holdPage(HOLD_MS);
    Serial.printf("BTN: short, staying on page %u\n", unsigned(currentPage + 1));
  }
}

static void longPress() {
  Serial.println(F("BTN: long, display rotated"));
  uiToggleFlip();
}

// Short and long presses act on release, the 3 s press as soon as it is long enough.
static void handleButton() {
  static int lastRaw = HIGH, stable = HIGH;
  static unsigned long changedMs = 0, pressedMs = 0;
  static bool nightDone = false;
  const unsigned long now = millis();
  const int raw = digitalRead(BTN_PIN);
  if (raw != lastRaw) {
    lastRaw = raw;
    changedMs = now;
  }
  if (raw != stable && now - changedMs >= DEBOUNCE_MS) {
    stable = raw;
    if (stable == LOW) {
      pressedMs = changedMs;
      nightDone = false;
    } else if (!nightDone) {
      if (changedMs - pressedMs >= LONG_PRESS_MS) longPress();
      else shortPress();
    }
  }
  if (stable == LOW && !nightDone && now - pressedMs >= NIGHT_PRESS_MS) {
    nightDone = true;
    setNight(!nightMode);
  }
}

static void handleSerial() {
  if (!Serial.available()) return;
  const int key = Serial.read();
  if (key >= '1' && key < '1' + int(PAGE_COUNT)) {
    currentPage = key - '1';
    holdPage(SERIAL_HOLD_MS);
    return;
  }
  switch (key) {
    case 'n': nextPage(); holdPage(SERIAL_HOLD_MS); break;
    case 'd': weatherDemo(); break;
    case 'g': greetingNextPreview(); break;
    case 'y': newYearRehearse(); break;
    case 'z': setNight(!nightMode); break;
    case 's': uiDumpFrame(); break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println(F("\n--- Clock, weather, aurora on ST7789 76x284 ---"));
  uiBegin();
  pinMode(BTN_PIN, INPUT_PULLUP);
  indoorBegin();
  wifiBegin();
  netBegin(NET_JOBS, sizeof(NET_JOBS) / sizeof(NET_JOBS[0]));
  mqttBegin();
  lastAutoSwitchMs = millis();
}

void loop() {
  handleButton();
  handleSerial();
  wifiUpdate();
  clockUpdate();
  indoorUpdate();
  nightUpdate();

  const unsigned long now = millis();
  if (nightMode) {
    // no page turning
  } else if (held && now - holdStartMs >= holdForMs) {
    held = false;
    Serial.println(F("hold over, pages turn again"));
    nextPage();
  } else if (!held && now - lastAutoSwitchMs >= PAGES[currentPage].showMs) {
    nextPage();
  }
  if (now - lastRenderMs >= RENDER_INTERVAL_MS) {
    lastRenderMs = now;
    render();
  }
  delay(5);
}
