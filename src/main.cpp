// Clock, weather, indoor climate (AHT10), aurora forecast, season greeting, fireworks
// and a spirit level test (ICM-20608-D) on the 2.25" 76x284 ST7789 LCD.
// Ported from ESP32_D0WD_1 and ESP32C3_LCD_LED_matrix_AHT10.
//
// BOOT button: click = hold this page, click again = next page (auto-switching
// resumes after 10 s); double click = rotate the display 180 degrees (remembered).
// Serial keys (115200): 1-7 go to a page, n next page, s screenshot, d demo weather
// values, g preview other greetings, y rehearse the New Year show.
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

static const uint8_t BTN_PIN = 0;  // BOOT, active low

static const unsigned long MANUAL_TIMEOUT_MS = 10000;
static const unsigned long RENDER_INTERVAL_MS = 33;  // the fireworks need ~30 fps
static const unsigned long DEBOUNCE_MS = 40;
static const unsigned long DOUBLE_CLICK_MS = 350;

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
static bool autoMode = true;
static unsigned long lastButtonMs = 0;
static unsigned long lastAutoSwitchMs = 0;
static unsigned long lastRenderMs = 0;

static void nextPage() { currentPage = (currentPage + 1) % PAGE_COUNT; }

static void render() {
  if (newYearShowing()) uiRenderPage(renderNewYearShow, 0, 0);
  else uiRenderPage(PAGES[currentPage].render, currentPage, PAGE_COUNT);
}

// True once per debounced press.
static bool buttonPressed() {
  static int lastRaw = HIGH, stable = HIGH;
  static unsigned long changedMs = 0;
  const unsigned long now = millis();
  const int raw = digitalRead(BTN_PIN);
  if (raw != lastRaw) {
    lastRaw = raw;
    changedMs = now;
  }
  if (now - changedMs >= DEBOUNCE_MS && raw != stable) {
    stable = raw;
    return stable == LOW;
  }
  return false;
}

static void holdPage() {
  autoMode = false;
  lastButtonMs = millis();
}

static void handleButton() {
  static bool clickPending = false;
  static unsigned long firstClickMs = 0;
  const unsigned long now = millis();
  if (buttonPressed()) {
    if (clickPending) {
      clickPending = false;
      uiToggleFlip();
    } else {
      clickPending = true;
      firstClickMs = now;
    }
  }
  if (clickPending && now - firstClickMs > DOUBLE_CLICK_MS) {
    clickPending = false;
    if (!autoMode) nextPage();
    holdPage();
  }
}

static void handleSerial() {
  if (!Serial.available()) return;
  const int key = Serial.read();
  if (key >= '1' && key < '1' + int(PAGE_COUNT)) {
    currentPage = key - '1';
    holdPage();
    return;
  }
  switch (key) {
    case 'n': nextPage(); holdPage(); break;
    case 'd': weatherDemo(); break;
    case 'g': greetingNextPreview(); break;
    case 'y': newYearRehearse(); break;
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
  lastAutoSwitchMs = millis();
}

void loop() {
  handleButton();
  handleSerial();
  wifiUpdate();
  clockUpdate();
  indoorUpdate();

  const unsigned long now = millis();
  if (!autoMode && now - lastButtonMs >= MANUAL_TIMEOUT_MS) {
    autoMode = true;
    lastAutoSwitchMs = now;
  }
  if (autoMode && now - lastAutoSwitchMs >= PAGES[currentPage].showMs) {
    nextPage();
    lastAutoSwitchMs = now;
  }
  if (now - lastRenderMs >= RENDER_INTERVAL_MS) {
    lastRenderMs = now;
    render();
  }
  delay(5);
}
