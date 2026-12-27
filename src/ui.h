#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>

#include "display.h"

// Off-screen canvas, palette, layout and drawing helpers shared by the pages.
// Pages draw a complete frame into `canvas`; uiRenderPage() blits it, so there is
// no flicker. Header-only, single translation unit: include from main.cpp only.
//
// The panel is 284x76, a letterbox: a big value on the left, details in a column
// on the right, and a strip along the bottom.

static const int16_t SCR_W = 284;
static const int16_t SCR_H = 76;
static const int16_t MARGIN_X = 8;
static const int16_t HEAD_Y = 28;    // vertical centre of the big value
static const int16_t SIDE_X = 192;   // left edge of the right-hand column
static const int16_t STATUS_X = 278; // WiFi and page dots, right edge

typedef void (*PageRenderFn)();

// Palette (RGB565), as in ESP32_D0WD_1.
#define COL_BG       0x0000
#define COL_TEXT     0xFFFF
#define COL_LABEL    0x8410
#define COL_HAIRLINE 0x39E7
#define COL_ACCENT   0x07FF
#define COL_OK       0x07E0
#define COL_WARN     0xFDA0
#define COL_ALARM    0xF800
#define COL_RAIN     0x5D1F  // light blue: pure blue text is unreadable on black

#define FONT_SMALL &fonts::FreeSans9pt7b
#define FONT_VALUE &fonts::FreeSansBold12pt7b
#define FONT_BIG   &fonts::DejaVu56

static lgfx::LGFX_Sprite canvas(&lcd);
static Preferences uiPrefs;
static bool uiFlipped = false;

// Call before WiFi starts: the canvas needs 43 kB of contiguous heap.
inline void uiBegin() {
  displayBegin();
  uiPrefs.begin("display", false);
  uiFlipped = uiPrefs.getBool("flip", false);
  lcd.setRotation(uiFlipped ? 3 : 1);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(SCR_W, SCR_H)) Serial.println(F("LCD: canvas allocation FAILED"));
  canvas.setTextWrap(false);
}

inline void uiToggleFlip() {
  uiFlipped = !uiFlipped;
  lcd.setRotation(uiFlipped ? 3 : 1);
  uiPrefs.putBool("flip", uiFlipped);
}

// Draw text vertically centred on y; returns its width.
inline int16_t uiText(const char *s, int16_t x, int16_t y, uint16_t color,
                      const lgfx::IFont *font,
                      lgfx::textdatum_t datum = lgfx::middle_left) {
  canvas.setFont(font);
  canvas.setTextColor(color);
  canvas.setTextDatum(datum);
  canvas.drawString(s, x, y);
  return canvas.textWidth(s);
}

// Degree sign and "C" beside a FONT_BIG value at HEAD_Y. The fonts have no degree
// sign, so it is drawn as a ring.
inline void uiDegreeC(int16_t x, uint16_t color) {
  canvas.drawCircle(x + 3, 11, 3, color);
  canvas.drawCircle(x + 3, 11, 2, color);
  uiText("C", x + 9, 16, color, FONT_VALUE);
}

inline void uiMessage(const char *title, const char *detail) {
  uiText(title, SCR_W / 2, 24, COL_WARN, FONT_VALUE, lgfx::middle_center);
  uiText(detail, SCR_W / 2, 52, COL_LABEL, FONT_SMALL, lgfx::middle_center);
}

// pageCount 0 = full-screen show: no status dots.
// held = staying on this page: its dot is amber instead of cyan.
inline void uiRenderPage(PageRenderFn render, size_t page, size_t pageCount, bool held = false) {
  canvas.fillScreen(COL_BG);
  render();
  if (pageCount == 0) {
    canvas.pushSprite(0, 0);
    return;
  }
  canvas.fillCircle(STATUS_X, 7, 3, WiFi.status() == WL_CONNECTED ? COL_OK : COL_ALARM);
  const int16_t step = pageCount > 1 ? min(10, 52 / int(pageCount - 1)) : 0;
  for (size_t i = 0; i < pageCount; i++) {
    const int16_t y = 20 + int16_t(i) * step;
    if (i == page) canvas.fillCircle(STATUS_X, y, 3, held ? COL_WARN : COL_ACCENT);
    else canvas.drawCircle(STATUS_X, y, 2, COL_LABEL);
  }
  canvas.pushSprite(0, 0);
}

// Dump the current frame over serial for tools/screenshot.py: one line per row of
// run-length coded RGB565, "colour*count" in hex. Blocks for a second or so.
inline void uiDumpFrame() {
  Serial.printf("FRAME %d %d\n", SCR_W, SCR_H);
  for (int y = 0; y < SCR_H; y++) {
    int x = 0;
    while (x < SCR_W) {
      const uint16_t c = canvas.readPixel(x, y);
      int n = 1;
      while (x + n < SCR_W && canvas.readPixel(x + n, y) == c) n++;
      Serial.printf("%x*%x ", unsigned(c), unsigned(n));
      x += n;
    }
    Serial.println();
  }
}
