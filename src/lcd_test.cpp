// Built only by the lcd_test environment: pio run -e lcd_test -t upload
// Test program for the 2.25" 76x284 ST7789 LCD. Cycles through test screens and
// takes single-key commands over serial (115200), so a wrong colour setting can
// be found without reflashing:
//   n next screen   p pause/resume   r rotate   i toggle inversion
//   c toggle RGB/BGR   h help
#include "display.h"

static const uint32_t SCREEN_MS = 4000;

static void label(const char* text, uint16_t fg, uint16_t bg) {
  lcd.setTextColor(fg, bg);
  lcd.setTextDatum(middle_center);
  lcd.setFont(lcd.width() > lcd.height() ? &fonts::FreeSansBold18pt7b
                                         : &fonts::FreeSansBold9pt7b);
  lcd.drawString(text, lcd.width() / 2, lcd.height() / 2);
}

static void screenRed()   { lcd.fillScreen(TFT_RED);   label("RED", TFT_WHITE, TFT_RED); }
static void screenGreen() { lcd.fillScreen(TFT_GREEN); label("GREEN", TFT_BLACK, TFT_GREEN); }
static void screenBlue()  { lcd.fillScreen(TFT_BLUE);  label("BLUE", TFT_WHITE, TFT_BLUE); }
static void screenWhite() { lcd.fillScreen(TFT_WHITE); label("WHITE", TFT_BLACK, TFT_WHITE); }

// A 1 px white frame on the outermost pixels plus a coloured block per corner.
// A missing side means the offsets are wrong.
static void screenGeometry() {
  const int w = lcd.width(), h = lcd.height(), s = 12;
  lcd.fillScreen(TFT_BLACK);
  lcd.fillRect(2, 2, s, s, TFT_RED);                   // top left
  lcd.fillRect(w - s - 2, 2, s, s, TFT_GREEN);         // top right
  lcd.fillRect(2, h - s - 2, s, s, TFT_BLUE);          // bottom left
  lcd.fillRect(w - s - 2, h - s - 2, s, s, TFT_YELLOW);  // bottom right
  lcd.drawRect(0, 0, w, h, TFT_WHITE);
  char buf[16];
  snprintf(buf, sizeof buf, "%dx%d", w, h);
  label(buf, TFT_WHITE, TFT_BLACK);
}

// Red, green, blue and grey ramps: shows banding and bad data bits.
static void screenGradient() {
  const int w = lcd.width(), h = lcd.height();
  lcd.startWrite();
  for (int x = 0; x < w; x++) {
    const uint8_t v = x * 255 / (w - 1);
    lcd.fillRect(x, 0,         1, h / 4,         lcd.color565(v, 0, 0));
    lcd.fillRect(x, h / 4,     1, h / 4,         lcd.color565(0, v, 0));
    lcd.fillRect(x, h / 2,     1, h / 4,         lcd.color565(0, 0, v));
    lcd.fillRect(x, h * 3 / 4, 1, h - h * 3 / 4, lcd.color565(v, v, v));
  }
  lcd.endWrite();
}

typedef void (*ScreenFn)();
struct Screen { const char* name; ScreenFn draw; };
static const Screen SCREENS[] = {
    {"red", screenRed},           {"green", screenGreen},
    {"blue", screenBlue},         {"white", screenWhite},
    {"geometry", screenGeometry}, {"gradient", screenGradient},
};
static const size_t SCREEN_COUNT = sizeof(SCREENS) / sizeof(SCREENS[0]);

static size_t current = 0;
static uint32_t shownAt = 0;
static bool paused = false;
static bool inverted = false;

static void show() {
  const uint32_t t0 = micros();
  SCREENS[current].draw();
  Serial.printf("screen %u/%u %-8s rot=%d %dx%d  %lu us\n", unsigned(current + 1),
                unsigned(SCREEN_COUNT), SCREENS[current].name, int(lcd.getRotation()),
                int(lcd.width()), int(lcd.height()), (unsigned long)(micros() - t0));
  shownAt = millis();
}

static void help() {
  Serial.println("n next | p pause | r rotate | i inversion | c RGB/BGR | h help");
}

static void handleKey(int key) {
  switch (key) {
    case 'n': current = (current + 1) % SCREEN_COUNT; show(); break;
    case 'p': paused = !paused; Serial.println(paused ? "paused" : "running"); break;
    case 'r': lcd.setRotation((lcd.getRotation() + 1) % 4); show(); break;
    case 'i':
      inverted = !inverted;
      lcd.invertDisplay(inverted);
      Serial.printf("inversion %s\n", inverted ? "ON" : "OFF");
      break;
    case 'c':
      Serial.printf("colour order %s\n", lcd.toggleColorOrder() ? "RGB" : "BGR");
      show();
      break;
    case 'h': help(); break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\nST7789 76x284 test, %s rev %d, PSRAM %s\n", ESP.getChipModel(),
                int(ESP.getChipRevision()), psramFound() ? "yes" : "no");
  Serial.printf("lcd init: %s\n", displayBegin() ? "ok" : "FAILED");
  help();
  show();
}

void loop() {
  if (Serial.available()) handleKey(Serial.read());
  if (!paused && millis() - shownAt >= SCREEN_MS) {
    current = (current + 1) % SCREEN_COUNT;
    show();
  }
}
