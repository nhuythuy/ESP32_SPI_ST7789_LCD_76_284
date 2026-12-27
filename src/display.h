#pragma once
#include <Arduino.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// 2.25" 76x284 ST7789 (ST7789P3) SPI panel.
//
// LovyanGFX rather than TFT_eSPI: size, offsets and colour order are plain
// configuration here, whereas TFT_eSPI needs its library files patched for this
// glass size, and a library update would undo that.

// --- Wiring ------------------------------------------------------------------
static const int PIN_MOSI = 23;  // LCD SDA
static const int PIN_SCLK = 18;  // LCD SCL
static const int PIN_CS   = 5;
static const int PIN_DC   = 17;  // board label TX2
static const int PIN_RST  = 16;  // board label RX2

// Backlight: -1 = not on a GPIO (BL strapped to a supply rail). If you move BL to
// a GPIO, set the pin here and the level that turns the light on. Do not drive a
// bare LED pin directly: a GPIO only delivers a few tens of mA.
static const int  PIN_BL       = -1;
static const bool BL_ON_LEVEL  = LOW;

// --- Panel -------------------------------------------------------------------
static const int PANEL_W = 76;
static const int PANEL_H = 284;
// The controller has 240x320 of memory and the glass sits in the middle of it.
static const int OFFSET_X = (240 - PANEL_W) / 2;  // 82
static const int OFFSET_Y = (320 - PANEL_H) / 2;  // 18
static const uint32_t SPI_HZ = 27000000;

class Lcd : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel_;
  lgfx::Bus_SPI bus_;

 public:
  Lcd() {
    auto b = bus_.config();
    b.spi_host = VSPI_HOST;
    b.spi_mode = 0;
    b.freq_write = SPI_HZ;
    b.spi_3wire = true;  // no MISO wire
    b.use_lock = true;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = PIN_SCLK;
    b.pin_mosi = PIN_MOSI;
    b.pin_miso = -1;
    b.pin_dc = PIN_DC;
    bus_.config(b);
    panel_.setBus(&bus_);

    auto p = panel_.config();
    p.pin_cs = PIN_CS;
    p.pin_rst = PIN_RST;
    p.pin_busy = -1;
    p.memory_width = 240;
    p.memory_height = 320;
    p.panel_width = PANEL_W;
    p.panel_height = PANEL_H;
    p.offset_x = OFFSET_X;
    p.offset_y = OFFSET_Y;
    p.readable = false;
    p.invert = false;     // colours look like a photo negative? -> true
    p.rgb_order = false;  // false = BGR. Red and blue swapped? -> true
    p.bus_shared = false;
    panel_.config(p);
    setPanel(&panel_);
  }

  // Live switches for the serial commands in main.cpp.
  bool toggleColorOrder() {
    auto p = panel_.config();
    p.rgb_order = !p.rgb_order;
    panel_.config(p);
    setRotation(getRotation());  // rewrites MADCTL
    return p.rgb_order;
  }
};

Lcd lcd;

inline bool displayBegin() {
  if (PIN_BL >= 0) {
    pinMode(PIN_BL, OUTPUT);
    digitalWrite(PIN_BL, BL_ON_LEVEL);
  }
  const bool ok = lcd.init();
  lcd.setRotation(1);  // landscape, 284x76
  lcd.fillScreen(TFT_BLACK);
  return ok;
}
