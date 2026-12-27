#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <math.h>

#include "ui.h"

// Spirit level test page: bubble, tilt and live values of an ICM-20608-D (accelerometer
// + gyroscope) on the I2C bus that indoorBegin() starts. Uncalibrated on purpose.

static const uint8_t IMU_ADDR = 0x69;
static const float LEVEL_FULL_DEG = 20.0f;  // tilt that puts the bubble at the rim
static const float LEVEL_OK_DEG = 1.0f;     // level within this: bubble turns green
static const float IMU_SMOOTH = 0.12f;      // share of each new sample (~0.3 s average)

static bool imuWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

static bool imuRead(uint8_t reg, uint8_t *data, size_t n) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(int(IMU_ADDR), int(n)) != int(n)) return false;
  for (size_t i = 0; i < n; i++) data[i] = Wire.read();
  return true;
}

static bool imuSetup() {
  uint8_t id = 0;
  if (!imuRead(0x75, &id, 1) || (id != 0xAE && id != 0xAF)) return false;  // 20608-D / -G
  return imuWrite(0x6B, 0x01)      // wake up
         && imuWrite(0x6C, 0x00)   // all axes on
         && imuWrite(0x1A, 0x04)   // gyro low-pass, 20 Hz
         && imuWrite(0x1B, 0x00)   // +-250 deg/s
         && imuWrite(0x1C, 0x00)   // +-2 g
         && imuWrite(0x1D, 0x04);  // accelerometer low-pass, ~20 Hz
}

// Smoothed values: acceleration x, y, z in g, then rotation x, y, z in deg/s. Sampled
// once per frame while the page is up. False = the sensor does not answer.
static bool imuSample(float out[6]) {
  static float avg[6];
  static bool ready = false;
  static unsigned long lastMs = 0, retryMs = 0;
  const unsigned long now = millis();
  if (!ready) {
    if (long(now - retryMs) < 0) return false;
    retryMs = now + 2000;
    if (!imuSetup()) return false;
    ready = true;
    lastMs = 0;
    delay(50);  // first samples after waking
  }
  uint8_t d[14];
  if (!imuRead(0x3B, d, sizeof(d))) {
    ready = false;
    return false;
  }
  const bool restart = lastMs == 0 || now - lastMs > 500;  // page has just come up
  lastMs = now;
  for (int i = 0; i < 6; i++) {
    const int at = i < 3 ? i * 2 : i * 2 + 2;  // bytes 6-7 are the chip temperature
    const float v = int16_t(d[at] << 8 | d[at + 1]) / (i < 3 ? 16384.0f : 131.0f);
    avg[i] = restart ? v : avg[i] + (v - avg[i]) * IMU_SMOOTH;
    out[i] = avg[i];
  }
  return true;
}

inline void renderLevelPage() {
  float v[6];
  if (!imuSample(v)) {
    uiMessage("Spirit level", "no answer from sensor");
    return;
  }
  const float tiltX = atan2f(v[0], sqrtf(v[1] * v[1] + v[2] * v[2])) * RAD_TO_DEG;
  const float tiltY = atan2f(v[1], sqrtf(v[0] * v[0] + v[2] * v[2])) * RAD_TO_DEG;
  const bool level = fabsf(tiltX) < LEVEL_OK_DEG && fabsf(tiltY) < LEVEL_OK_DEG;
  const uint16_t color = level ? COL_OK : COL_WARN;

  // Bubble: drifts to the high side, like the real thing (+Y is up on the screen).
  const int16_t cx = 38, cy = 37, r = 34, bubble = 8;
  canvas.drawCircle(cx, cy, r, COL_LABEL);
  canvas.drawCircle(cx, cy, bubble + 3, COL_LABEL);
  canvas.drawFastHLine(cx - r, cy, 2 * r, COL_HAIRLINE);
  canvas.drawFastVLine(cx, cy - r, 2 * r, COL_HAIRLINE);
  float dx = tiltX / LEVEL_FULL_DEG, dy = -tiltY / LEVEL_FULL_DEG;
  const float len = sqrtf(dx * dx + dy * dy);
  if (len > 1) {
    dx /= len;
    dy /= len;
  }
  canvas.fillCircle(cx + lroundf(dx * (r - bubble - 1)), cy + lroundf(dy * (r - bubble - 1)), bubble, color);

  // Tilt in degrees, then a row of g and a row of deg/s for x, y, z.
  char buf[12];
  const float tilt[2] = {tiltX, tiltY};
  for (int i = 0; i < 2; i++) {
    const int16_t x = 84 + i * 95;
    uiText(i ? "Y" : "X", x, 13, COL_LABEL, FONT_VALUE);
    snprintf(buf, sizeof(buf), "%.1f", tilt[i]);
    const int16_t end = x + 20 + uiText(buf, x + 20, 13, color, FONT_VALUE);
    canvas.drawCircle(end + 4, 7, 2, color);
  }
  for (int row = 0; row < 2; row++) {
    const int16_t y = row ? 63 : 40;
    uiText(row ? "dps" : "g", 84, y, COL_LABEL, FONT_SMALL);
    for (int i = 0; i < 3; i++) {
      const float value = v[row * 3 + i];
      snprintf(buf, sizeof(buf), !row ? "%.2f" : fabsf(value) < 99.95f ? "%.1f" : "%.0f", value);
      uiText(buf, 166 + i * 50, y, COL_TEXT, FONT_SMALL, lgfx::middle_right);
    }
  }
}
