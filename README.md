# ESP32 info display on a 76×284 ST7789 LCD

A small desk display built from a classic ESP32 DevKit and a 2.25" SPI LCD. It
turns through seven pages: clock, weather, indoor climate, aurora forecast, season
greeting, fireworks and a spirit level. Built with PlatformIO, the Arduino framework
and [LovyanGFX](https://github.com/lovyan03/LovyanGFX).

![Clock page](docs/clock.png)

## Pages

| | Page | Shown for | What it shows |
|---|---|---|---|
| 1 | [Clock](#clock) | 8 s | Time, date and a seconds bar |
| 2 | [Weather](#weather) | 6 s | Outdoor temperature, next rain or snow, sunrise and sunset |
| 3 | [Indoor](#indoor) | 6 s | Room temperature and humidity |
| 4 | [Aurora](#aurora) | 6 s | Chance of northern lights in the next 24 hours |
| 5 | [Greeting](#greeting) | 5 s | Norwegian greeting for the season or holiday |
| 6 | [Fireworks](#fireworks) | 10 s | Animated fireworks |
| 7 | [Spirit level](#spirit-level) | 8 s | Bubble, tilt and raw motion sensor values |

The dots on the right edge show the status:

- **Top dot:** WiFi, green when connected and red when not.
- **The other dots:** one per page, with the current page filled in. It is cyan while
  pages turn by themselves and amber while a page is held.

### Clock

The time comes from the internet (NTP) and follows Norwegian summer and winter time.
The bar fills up once a minute.

### Weather

![Weather page](docs/weather.png)

Forecast for Trondheim from [Open-Meteo](https://open-meteo.com), updated every
15 minutes.

- **Temperature** is cyan at 0 °C or below and amber from 25 °C. From −10 °C and
  colder it is shown without a decimal.
- **Right side:** the next rain or snow today or tomorrow, and the hour it starts.
  `+1` means tomorrow. If none is expected, it shows "Cloudy" or "Sunny" and "dry".
- **Bottom:** the next sunrise and sunset, whichever comes first on the left.

### Indoor

![Indoor page](docs/indoor.png)

Read from an AHT10 sensor every 5 seconds. Humidity is orange ("Dry air") below 30 %,
green ("Humidity OK") from 30 to 60 %, and blue ("Humid air") above 60 %.

### Aurora

![Aurora page](docs/aurora.png)

Based on NOAA's forecast of the Kp index, which runs from 0 to 9 and measures
geomagnetic activity. Updated every 30 minutes.

- **Large number:** the highest Kp expected while it is dark in Trondheim in the next
  24 hours.
- **Right side:** the verdict, the hours when it peaks, and the cloud cover then.
- **Bars:** the next 24 hours in 3-hour steps. Filled bars are dark hours. Outlined
  bars are hours too light to see anything.

| Kp | Verdict |
|---|---|
| below 2 | Unlikely |
| 2 to 3.5 | Possible |
| 3.5 to 5 | Likely |
| 5 and above | Strong! |

These limits are rough estimates for Trondheim, not official thresholds. The verdict
does not take clouds into account, so check the percentage too. In summer, when it
never gets dark, the page says "Too light".

### Greeting

![Greeting page](docs/greeting.png)

The text and colours follow the date:

| When | Greeting |
|---|---|
| 26 December – 6 January | Godt nyttår |
| 7 January – February | God vinter |
| March – May | God vår |
| Palm Sunday – Easter Monday | God påske |
| 17 May | Gratulerer med dagen |
| June – August | God sommer |
| 23 June | God sankthans |
| September – 24 October | God høst |
| 25 – 31 October | Happy Halloween |
| 1 November – 25 December | God jul |

Until the clock has been set, it says "God dag! Have a nice day!".

### Fireworks

![Fireworks page](docs/fireworks.png)

**New Year show:** on 31 December at 23:59:50 the display counts down from 10,
whichever page is showing. A minute of fireworks follows, with the new year on top for
the first 10 seconds. The show is skipped if night mode was
switched on by hand that evening.

### Spirit level

![Spirit level page](docs/level.png)

A test page for an ICM-20608-D motion sensor, without calibration.

- **Bubble:** drifts to the higher side and reaches the rim at 20° of tilt. It turns
  green when both angles are within 1°.
- **X / Y:** tilt in degrees.
- **g:** acceleration on the X, Y and Z axes.
- **dps:** rotation on the X, Y and Z axes, in degrees per second.

## Buttons

**BOOT** controls the display:

| Press | Function |
|---|---|
| Short | Stay on this page for 5 minutes. The page dot turns amber. |
| Short, while a page is held | Go to the next page and let the pages turn again |
| Long (about 1 second, then release) | Rotate the display 180°. Remembered after a restart. |
| Very long (3 seconds) | [Night mode](#night-mode) on or off |
| Short, in night mode | Show the pages again, for 5 minutes during the night hours |

**EN** restarts the board. It is wired to the chip's reset and cannot be given another
function.

Do not hold BOOT while pressing EN or connecting power. That starts the board in
programming mode with a blank screen. Press EN to get out of it.

### Night mode

![Night mode](docs/night.png)

Only the time, in orange, with the backlight dimmed to 1 %.

It switches on by itself at 22:00 and off at 07:00. The button still works:

| Press | From 22:00 to 07:00 | During the day |
|---|---|---|
| Short | Shows the pages at full brightness, then goes dark again 5 minutes after the last short press | Ends night mode, if it was switched on by hand |
| Long (about 1 second) | Rotates the display | Rotates the display |
| Very long (3 seconds) | Ends night mode until 22:00 the next evening. Press again to switch it back on. | Switches night mode on or off |

- **New Year's Eve:** the automatic night mode waits until 00:05, so the countdown and
  fireworks are shown.
- **After a restart at night:** the display starts bright and goes dark once it has the
  time from the internet, normally within 10 seconds or so.

## MQTT reports

The board sends the AHT10's temperature and humidity to a HiveMQ Cloud broker, encrypted
and with the broker's certificate checked. Reports go out every 5 minutes, also in night
mode.

| Topic | Content (retained) |
|---|---|
| `nodes/<mac>/data` | the readings |
| `nodes/<mac>/status` | `online`, or `offline` when the board has been silent for 1 to 1.5 minutes |

`<mac>` is the board's full MAC address, lower case without colons. The serial log shows
the topic at every start.

```json
{"ts":"2026-12-29T09:15:00.000Z",
 "fs":{"temperature":20.1,"humidity":49,"human_detected":null},
 "node":{"ssid":"...","bssid":"...","ip":"...","rssi":-62}}
```

- `ts` is UTC. A reading that is missing is `null`. `human_detected` always is, because
  this board has no presence sensor.
- `node` is sent once: in the first report after a start, and again when the access point
  or the IP address has changed.

Broker and login are in `src/secrets.h`. Without a host there, nothing is reported.

## Wiring

![Wiring diagram](docs/WIRING.svg)

| LCD (ST7789) | ESP32 |
|---|---|
| SDA (MOSI) | GPIO23 |
| SCL (SCK) | GPIO18 |
| CS | GPIO5 |
| DC | GPIO17 (TX2) |
| RST | GPIO16 (RX2) |
| VCC / GND | 3V3 / GND |
| BL (backlight) | GPIO4 |

| I2C sensors | ESP32 |
|---|---|
| SDA | GPIO21 |
| SCL | GPIO22 |
| VCC / GND | 3V3 / GND |

Both sensors share the I2C bus: the AHT10 at address `0x38` and the ICM-20608-D at
`0x69`. They are optional. Without one, its page says that the sensor does not answer
and the rest keeps working.

The backlight is dimmed with PWM. On this module BL turns the light on when low and
draws only 2 mA, so it connects straight to the pin. Other modules differ: check the
current first, and see the notes at `PIN_BL` in `src/display.h`.

GPIO16 and 17 are not available on ESP32-WROVER modules, which use them for PSRAM.

## Getting started

1. Install [PlatformIO](https://platformio.org).
2. Add your WiFi networks. The board tries them in order, so put the most used one
   first:

   ```bash
   cp src/secrets.example.h src/secrets.h
   ```

   `src/secrets.h` is ignored by git, so your passwords are not committed. The MQTT broker
   and its login go in the same file.
3. Build and flash:

   ```bash
   pio run -t upload
   ```

To check only the LCD, flash the panel test, which shows plain colours, a frame and
gradients:

```bash
pio run -e lcd_test -t upload
```

## Settings

| What | Where |
|---|---|
| Pages, their order and duration | `PAGES[]` in `src/main.cpp` |
| Hold time and press lengths | `HOLD_MS`, `LONG_PRESS_MS`, `NIGHT_PRESS_MS` in `src/main.cpp` |
| Backlight brightness, day and night | `BACKLIGHT_DAY`, `BACKLIGHT_NIGHT` in `src/main.cpp` |
| Night mode hours | `NIGHT_START`, `NIGHT_END` in `src/main.cpp`, in minutes after midnight: 22:30 is `22 * 60 + 30`. Set both to the same value to turn the schedule off. |
| How long a short press lights the display at night | `NIGHT_PEEK_MS` in `src/main.cpp` |
| Location for weather and aurora | `WEATHER_LAT`, `WEATHER_LON` in `src/weather_page.h` |
| Time zone | `TZ_INFO` in `src/clock_page.h`, and `timezone=` in the URL in `src/weather_page.h` |
| Aurora limits | `KP_POSSIBLE`, `KP_LIKELY`, `KP_STRONG` in `src/aurora_page.h` |
| Time between MQTT reports | `MQTT_INTERVAL_MS` in `src/mqtt_report.h` |
| Indoor temperature correction | `AHT_TEMP_OFFSET` in `src/indoor_page.h` |
| Greeting dates and texts | `src/greeting_calendar.h` |
| LCD pins, offsets and colour order | `src/display.h` |

To add a page, write a function that draws into `canvas` and add it to `PAGES[]`.

## Serial commands

Open the monitor with `pio device monitor` (115200 baud) and press a key:

| Key | Function |
|---|---|
| `1` – `7` | Go to that page and stay for 10 seconds |
| `n` | Next page, and stay for 10 seconds |
| `z` | Night mode on or off |
| `y` | Rehearse the New Year show |
| `g` | Preview greetings for other dates |
| `d` | Show made-up weather values, to check the layout |
| `s` | Send the current picture, used by the screenshot tool |

The screenshot tool saves every page as a PNG. It needs `pyserial`, which PlatformIO's
own Python already has:

```bash
~/.platformio/penv/bin/python tools/screenshot.py page
```

## Data sources

- Weather: [Open-Meteo](https://open-meteo.com)
- Aurora: [NOAA Space Weather Prediction Center](https://www.swpc.noaa.gov)

Neither needs an account or a key. These two connections are encrypted, but the server
certificates are not checked.
