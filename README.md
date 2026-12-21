# ESP32-S3 Knob firmware: multi-app launcher

PlatformIO (Arduino + LVGL 8.4) firmware for the
[Waveshare ESP32-S3-Knob-Touch-LCD-1.8](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8),
ESP32-S3 side. Apps are full-screen pages: **swipe up/down to switch apps**
(dots on the right show the page). Included apps:

- **gqrx** - remote tuning dial for [gqrx](https://gqrx.dk) over its remote
  control TCP interface.
- **radar** - live aircraft around EDFM Mannheim from adsb.lol. See below.
- **pomodoro** - focus/break timer (default 25/5 min) with a haptic alarm.
- **hello** - "Hello, world!" example that counts knob detents.
- **QMX+** - tuning dial for a QRP Labs QMX/QMX+ transceiver over CAT on
  USB-C (the knob is USB host via the ESP-IDF USB Host Library; the Arduino
  TinyUSB host cannot enumerate the QMX: 256-byte descriptor buffer).
  See below.

## gqrx app

1. Copy `include/secrets.example.h` to `include/secrets.h` (git-ignored) and
   set the WLAN SSID/password and the gqrx host/port, then build and flash.
2. In gqrx, enable *Tools → Remote control*, and in *Tools → Remote control
   settings* add the knob's IP address to the allowed hosts (gqrx only allows
   127.0.0.1 by default and silently drops other clients). The knob shows its
   IP on screen while it can't connect.
3. The main screen shows the frequency, the demodulator mode with its
   bandwidth, and the link status. **Fast turning retunes by a fixed
   step** of 1 kHz per detent, **slow turning by 100 Hz** (detents more
   than 70 ms apart). Tuning snaps to the step, so the digits below it
   become zero.

Some gqrx builds (including the local fork with *wait for 1st F command*)
don't report frequency or mode until a client has sent one `F` command. The
knob then shows the last known frequency in grey with *turn knob to sync*;
the first detent tunes gqrx to that frequency ± one step, after which it
follows gqrx normally. The last frequency is saved a few seconds after tuning.

## radar app

Aircraft around EDFM Mannheim City (set in `src/apps/radar/adsb_client.h`),
north up, from the free [adsb.lol](https://adsb.lol) API (no key, uses the
WLAN from `secrets.h`).

- Each aircraft: square, 1-minute heading line, callsign, flight level
  (`+`/`-` when climbing/descending) and ground speed, coloured by altitude
  like on ADS-B Exchange. Emergency squawks are red.
- Trace: the positions of the last 3 min, recorded while the page is shown.
- Tap an aircraft (or its label) for details: registration, type, altitude
  and selected altitude, vertical rate, speed, track, squawk, distance and
  bearing. Tap the card or empty space to close it.
- Turn the knob to zoom: 1, 2, 5, 10, 20 ... 100 km (saved).
- Fetches only while the page is shown, every 30 s (adsb.lol allows about
  500 requests a day per IP); positions are dead-reckoned in between.

## pomodoro app

- Tap the time to start / pause. Long-press it to reset to a fresh focus phase.
- When a phase ends, the motor buzzes at full strength and the whole screen
  flashes in the phase colour (two 400 ms pulses every 1.2 s, on any page).
  It stops after 5 s or when you tap the screen. A tap during the alarm, or
  later on the time, starts the next phase.
- Lengths: tap *Focus* or *Break* at the bottom, then turn the knob while the
  timer is stopped or paused (1 min per detent, 5 min when turning fast,
  1-120 min). They are saved.

## QMX+ app

Same screen and tuning as the gqrx app (1 kHz fast / 100 Hz slow,
snapping). Shows frequency, mode and TX. Swipe left / right for band
down / up (`BD;` / `BU;`).
CAT per the QMX CAT manual (`cat_1_04_004.pdf`): polls `IF;` every 150 ms,
tunes with `FA<11 digits>;`.

- Connect the QMX+ to the knob's USB-C with a data cable. As with the PC,
  the plug orientation picks the S3 or the secondary ESP32; flip it if the
  page keeps saying *connect the QMX+*. Tested working with a QMX+ (the knob
  runs on its battery; the radio enumerates fine).
- USB host code: ESP-IDF USB Host Library with a small CDC-ACM driver
  (`usb_cdc_host.cpp`). The core's IDF build enables the enumeration filter,
  so an `enum_filter_cb` is required or every device is silently refused.
- **USB host mode runs only while the QMX+ page is shown.** Meanwhile the
  S3's native USB belongs to the host controller (no USB serial log, no
  flashing). Swiping to another page hands the port back to USB-Serial-JTAG,
  so flashing works again without BOOT.

## Setup

Tooling (Python 3.12 + PlatformIO) is managed by [pixi](https://pixi.sh):

```bash
pixi install
```

PlatformIO downloads the ESP32 toolchain into `~/.platformio` on the first build.

## VS Code

1. `pixi run setup-vscode` - the PlatformIO IDE extension rejects conda-based
   Pythons such as pixi's, so this creates a plain venv `.pio-core/` from the
   pixi Python with the same PlatformIO version, and writes its absolute path
   into `platformio-ide.customPATH` in `.vscode/settings.json`.
   Re-run it after moving/cloning the project or changing the pixi environment.
2. Open the folder in VS Code and install the recommended extensions
   (PlatformIO IDE, C/C++, Pixi, Even Better TOML).
3. Use the PlatformIO toolbar (build ✓, upload →, monitor 🔌), or
   *Terminal → Run Build Task* (⇧⌘B) for the `pixi:` tasks.
4. Debugging: select the `knob-debug` environment and press F5. It uses the
   S3's built-in USB-JTAG, no probe needed.

`c_cpp_properties.json` and `launch.json` are generated by PlatformIO
(`pixi run pio project init --ide vscode`) and not committed.

## Tasks

| Command | What it does |
| --- | --- |
| `pixi run build` | Build release firmware |
| `pixi run build-debug` | Build with verbose logging |
| `pixi run upload` | Flash over USB |
| `pixi run monitor` | Serial monitor (115200) |
| `pixi run flash` | Upload, then open the monitor |
| `pixi run size` | Build, then print the size map by component (`scripts/mapsize.py`) |
| `pixi run clean` | Remove build output |
| `pixi run compiledb` | Generate `compile_commands.json` for clangd |

Any other PlatformIO command: `pixi run pio <args>` (or `pixi shell`).

**USB:** the Type-C plug orientation selects which MCU is connected
(ESP32-S3 or the secondary ESP32). If upload finds no device, flip the cable.
If the S3 doesn't enumerate, hold BOOT while plugging in.

## Layout

```
include/board_pins.h   all GPIOs and I2C addresses
include/lv_conf.h      LVGL configuration
include/secrets.h      WLAN + gqrx host (git-ignored; template secrets.example.h)
src/main.cpp           boot sequence, app list (page order)
src/core/              app interface (app.h), launcher (swipe pager), WLAN,
                       tuner_view (shared radio tuning screen)
src/apps/gqrx/         gqrx app: UI, remote control client task, settings
src/apps/radar/        radar app: UI + adsb.lol client task
src/apps/pomodoro/     pomodoro timer app
src/apps/hello/        "Hello, world!" example app
src/apps/qmx/          QMX+ app: UI + CAT client over USB host
src/hal/               display (ST77916 QSPI), touch (CST816D), knob,
                       haptics (DRV2605), LVGL input devices
```

### Adding an app

1. Create `src/apps/<name>/` with a `const core::App app` (see
   `src/core/app.h`): `create()` builds the UI into the page it is given,
   `onKnob()` receives detents while the app is visible, `tick()` runs every
   40 ms while visible, `onShow()`/`onHide()` are optional.
2. Add `&apps::<name>::app` to `kApps` in `src/main.cpp`.

## Hardware notes

- Display: 360x360 ST77916 over QSPI, mounted rotated 180°. Uses a board-specific
  init sequence (`src/hal/panel_init.h`); the Arduino_GFX default fades to black.
- Knob: not quadrature — each direction pulses its own line, once per detent; sampled at 1 kHz.
- BOOT button (GPIO0) acts as the LVGL encoder press.
- Audio (PCM5100A), classic BT and the second encoder belong to the secondary
  ESP32-U4WDH and are not handled here.
- Battery sense pin/divider (`PIN_BAT_ADC`, `BAT_DIVIDER_RATIO`) are unverified.
