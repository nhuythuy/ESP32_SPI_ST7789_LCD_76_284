#pragma once
#include <Arduino.h>
#include <Wire.h>

#include "ui.h"

// Indoor temperature and humidity from an AHT10 on I2C, and its page.

static const int PIN_I2C_SDA = 21;
static const int PIN_I2C_SCL = 22;
static const uint8_t AHT_ADDR = 0x38;

static const unsigned long AHT_INTERVAL_MS = 5000;  // more often would warm the sensor
static const unsigned long AHT_MEASURE_MS = 80;     // datasheet: at least 75 ms
static const uint8_t AHT_MAX_FAILS = 3;             // then the last reading is dropped

// Added to the reading, if the sensor sits near something warm.
static const float AHT_TEMP_OFFSET = 0.0f;

// Comfort limits, % relative humidity.
static const float RH_DRY = 30.0f;
static const float RH_HUMID = 60.0f;

static bool indoorValid = false;
static float indoorTempC = 0;
static float indoorHumidity = 0;

static bool ahtSend(uint8_t a, uint8_t b, uint8_t c) {
  Wire.beginTransmission(AHT_ADDR);
  Wire.write(a);
  Wire.write(b);
  Wire.write(c);
  return Wire.endTransmission() == 0;
}

static bool ahtRead() {
  uint8_t d[6];
  if (Wire.requestFrom(int(AHT_ADDR), 6) != 6) return false;
  for (uint8_t &v : d) v = Wire.read();
  if ((d[0] & 0x88) != 0x08) return false;  // still busy, or not calibrated
  const uint32_t rh = uint32_t(d[1]) << 12 | uint32_t(d[2]) << 4 | d[3] >> 4;
  const uint32_t t = uint32_t(d[3] & 0x0F) << 16 | uint32_t(d[4]) << 8 | d[5];
  if (rh == 0 && t == 0) return false;  // bus stuck low
  indoorHumidity = rh * 100.0f / 1048576.0f;
  indoorTempC = t * 200.0f / 1048576.0f - 50.0f + AHT_TEMP_OFFSET;
  return true;
}

inline void indoorBegin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Wire.setTimeOut(20);
}

// Call every loop. Never waits for the sensor: it starts a measurement and collects
// the result on a later call. A sensor that stops answering is set up again.
inline void indoorUpdate() {
  static bool ready = false, measuring = false;
  static uint8_t fails = 0;
  static unsigned long nextMs = 0;
  static bool logged = false;
  const unsigned long now = millis();
  if (long(now - nextMs) < 0) return;

  bool ok;
  if (!ready) {
    ok = ready = ahtSend(0xE1, 0x08, 0x00);  // load calibration
    nextMs = now + (ok ? 50 : AHT_INTERVAL_MS);
  } else if (!measuring) {
    ok = measuring = ahtSend(0xAC, 0x33, 0x00);
    nextMs = now + (ok ? AHT_MEASURE_MS : AHT_INTERVAL_MS);
  } else {
    ok = ahtRead();
    measuring = false;
    nextMs = now + AHT_INTERVAL_MS;
    if (ok) {
      fails = 0;
      if (!indoorValid) Serial.printf("AHT10: %.1f C, %.0f %%\n", indoorTempC, indoorHumidity);
      indoorValid = true;
      logged = false;
    }
  }
  if (ok) return;
  ready = false;
  if (fails < AHT_MAX_FAILS) fails++;
  if (fails == AHT_MAX_FAILS) indoorValid = false;
  if (!logged) Serial.println(F("AHT10: no answer, check wiring (SDA=21, SCL=22)"));
  logged = true;
}

// Page: temperature left, humidity right, comfort word along the bottom.
inline void renderIndoorPage() {
  if (!indoorValid) {
    uiMessage("Indoor", "no answer from AHT10");
    return;
  }
  char buf[12];
  snprintf(buf, sizeof(buf), "%.1f", indoorTempC);
  const int16_t x = MARGIN_X + uiText(buf, MARGIN_X, HEAD_Y, COL_TEXT, FONT_BIG) + 5;
  uiDegreeC(x, COL_TEXT);

  const bool dry = indoorHumidity < RH_DRY, humid = indoorHumidity > RH_HUMID;
  const uint16_t color = dry ? COL_WARN : humid ? COL_RAIN : COL_OK;
  snprintf(buf, sizeof(buf), "%.0f%%", indoorHumidity);
  uiText(buf, SIDE_X, HEAD_Y, color, &fonts::FreeSansBold18pt7b);

  canvas.drawFastHLine(MARGIN_X, 53, SCR_W - 2 * MARGIN_X - 6, COL_HAIRLINE);
  uiText("Indoor", MARGIN_X, 65, COL_ACCENT, FONT_SMALL);
  uiText(dry ? "Dry air" : humid ? "Humid air" : "Humidity OK", 150, 65, color, FONT_SMALL);
}
