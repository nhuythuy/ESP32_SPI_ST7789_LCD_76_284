#pragma once
#include <Arduino.h>
#include <time.h>

#include "ui.h"
#include "greeting_calendar.h"

// Season greeting for today's date ("Godt nyttår 2027!"), in the season's colours,
// with a few twinkling stars. The dates and texts are in greeting_calendar.h.

// The library's fonts are ASCII only. The greetings need just two more letters, so
// they are built from "a" and "o" plus a drawn ring or stroke.
struct GreetFont {
  const lgfx::IFont *font;
  int8_t xHeight;  // height of a lower-case letter
  int8_t ringR;
};
static const GreetFont GREET_FONTS[] = {
    {&fonts::FreeSansBold18pt7b, 19, 4},
    {&fonts::FreeSansBold12pt7b, 13, 3},
};

// Draw UTF-8 text with its baseline at y (or only measure it); returns the width.
static int16_t greetText(const char *s, int16_t x, int16_t y, const GreetFont &f, bool draw) {
  canvas.setFont(f.font);
  canvas.setTextColor(TFT_WHITE);
  canvas.setTextDatum(lgfx::baseline_left);
  const int16_t x0 = x;
  while (*s) {
    char one[2] = {*s++, 0};
    char mark = 0;
    if (uint8_t(one[0]) == 0xC3 && *s) {  // two-byte letters: å = C3 A5, ø = C3 B8
      const uint8_t second = uint8_t(*s++);
      mark = second == 0xA5 ? 'a' : second == 0xB8 ? 'o' : 0;
      one[0] = mark ? mark : '?';
    }
    const int16_t w = canvas.textWidth(one);
    if (draw) {
      canvas.drawString(one, x, y);
      const int16_t top = y - f.xHeight;
      if (mark == 'a') {
        canvas.fillCircle(x + w / 2, top - f.ringR - 1, f.ringR, TFT_WHITE);
        canvas.fillCircle(x + w / 2, top - f.ringR - 1, f.ringR - 2, TFT_BLACK);
      } else if (mark == 'o') {
        for (int k = -1; k <= 1; k++) canvas.drawLine(x + 1 + k, y + 1, x + w - 2 + k, top - 1, TFT_WHITE);
      }
    }
    x += w;
  }
  return x - x0;
}

static void greetLine(const char *s, int16_t y) {
  const size_t last = sizeof(GREET_FONTS) / sizeof(GREET_FONTS[0]) - 1;
  const int16_t usable = STATUS_X - 8;
  size_t i = 0;
  while (i < last && greetText(s, 0, 0, GREET_FONTS[i], false) > usable) i++;
  greetText(s, (usable - greetText(s, 0, 0, GREET_FONTS[i], false)) / 2 + 2, y, GREET_FONTS[i], true);
}

static uint16_t rgbMix(uint32_t a, uint32_t b, float f) {
  const int r = (a >> 16 & 255) + (int(b >> 16 & 255) - int(a >> 16 & 255)) * f;
  const int g = (a >> 8 & 255) + (int(b >> 8 & 255) - int(a >> 8 & 255)) * f;
  const int bl = (a & 255) + (int(b & 255) - int(a & 255)) * f;
  return lcd.color565(r, g, bl);
}

// Serial key 'g' steps through a few dates to check texts and widths (0 = today).
static const uint8_t GREET_PREVIEW[][2] = {{0, 0}, {5, 17}, {6, 23}, {9, 10}, {10, 28}, {12, 20}, {13, 0}};
static size_t greetPreview = 0;
inline void greetingNextPreview() {
  greetPreview = (greetPreview + 1) % (sizeof(GREET_PREVIEW) / sizeof(GREET_PREVIEW[0]));
}

inline void renderGreetingPage() {
  struct tm t = {};
  bool known = getLocalTime(&t, 0);
  int month = t.tm_mon + 1, day = t.tm_mday;
  if (greetPreview) {
    month = GREET_PREVIEW[greetPreview][0];
    day = GREET_PREVIEW[greetPreview][1];
    if (month > 12) known = false;
  }
  greeting::Greeting g = greeting::forDate(known, t.tm_year + 1900, month, day);

  // Two lines: "Godt nyttår" / "2027!", or "God dag!" / "Have a nice day!".
  char *second = strstr(g.text, " - ");
  if (second) {
    *second = 0;
    second += 3;
  } else if ((second = strrchr(g.text, ' '))) {
    *second++ = 0;
  }
  // 18 pt at most: with 24 pt the tails of g, j and y ran into the second line.
  greetLine(g.text, 31);
  if (second) greetLine(second, 68);

  // Fade each line from the theme's top colour to its bottom colour.
  for (int y = 0; y < SCR_H; y++) {
    const float f = constrain((y - (y < 41 ? 6 : 43)) / 25.0f, 0.0f, 1.0f);
    const uint16_t c = rgbMix(g.top, g.bottom, f);
    for (int x = 0; x < STATUS_X - 5; x++)
      if (canvas.readPixel(x, y)) canvas.drawPixel(x, y, c);
  }

  // Stars: each one fades in and out, then moves somewhere else.
  for (uint32_t i = 0; i < 22; i++) {
    const uint32_t ms = millis() + i * 397;
    const uint32_t hash = (ms / 1800 + i * 101) * 2654435761u;
    const int x = 2 + (hash >> 8) % (STATUS_X - 12), y = 2 + (hash >> 20) % (SCR_H - 4);
    const float phase = (ms % 1800) / 900.0f;
    if (canvas.readPixel(x, y)) continue;  // behind the text
    canvas.drawPixel(x, y, rgbMix(0, i & 1 ? g.top : g.bottom, phase < 1 ? phase : 2 - phase));
  }
}
