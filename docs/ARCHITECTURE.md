# BeMeshLink T-Deck firmware: architecture

Firmware for the LilyGo T-Deck Plus (ESP32-S3, 16 MB flash, 8 MB PSRAM, ST7789 320x240, GT911 touch,
I2C keyboard, trackball, SX1262, L76K GPS, SD slot). MeshCore does the radio, routing and crypto; the
screen, apps and bemeshlink.app integration are ours.

```
src/
  main.cpp          device entry: board, radio, MeshCore companion node (BLE for phone apps), UI loop
  board/            target.{h,cpp}: radio, RTC, GPS objects; TDeckBoard (from MeshCore, MIT)
  mesh/             MyMesh + DataStore copied from MeshCore companion_radio (see mesh/README.md)
  hal/              device only: ST7789 display, keyboard/trackball/touch, USB developer console
  core/             portable interfaces apps use: mesh_api, net, gps, power, settings, sys
                    *_device.cpp = ESP32 implementation, *_sim.cpp = desktop simulator
  ui/               design tokens, shared widgets, navigation, launcher, status bar (ui.h)
  apps/<id>/        one folder per app; registry.cpp lists them in launcher order
sim/                desktop simulator: renders src/ui + src/apps to PNG (sim/README.md)
tests/              host unit tests (tests/run.sh)
tools/              version stamping, device console client
```

## Rules

- Apps include `lvgl.h`, `ui/ui.h` and `core/*.h` only. Anything that needs Arduino, ESP-IDF or MeshCore
  goes in a `*_device.cpp` file with a `*_sim.cpp` twin, so every screen also builds in the simulator.
- `core/mesh_bridge.h` (device only) reaches MyMesh internals when `mesh_api.h` is not enough.
- One task runs the mesh, the UI and SPI. Network calls go through `net::request` (worker task,
  callback on the UI task). Never block the loop for more than a few milliseconds.
- The display shares the SPI bus with the radio and SD card: touch SPI only from the main loop.
- Every screen is built from `ui::` widgets and colour tokens. Look changes go in `ui/theme.cpp`.
- French is the interface language. Accented text needs the custom fonts in `ui/fonts/`.
- Version: `VERSION` file, stamped as `BML_VERSION`; git revision as `BML_GIT_REV`.
- Memory: internal RAM belongs to Wi-Fi, Bluetooth and the drivers. Blocks above 128 bytes, the LVGL
  draw buffer and TLS buffers live in PSRAM (`main.cpp`, `hal/display.cpp`, `core/net_device.cpp`).
- CPU: 240 MHz while the screen is on or a network job runs, 80 MHz otherwise (`core/power_device.cpp`).
  Long computations on core 0 (TLS) starve its idle task: the network worker suspends that core's
  task watchdog for the length of a request; run such jobs on it (`net::run`), not on a new task.
- Never project coordinates in a draw callback: double trigonometry is software on the ESP32-S3.
  The map caches integer world coordinates (`apps/map/map.cpp`, projection cache).
- Pending writes: register them with `power::at_off` (from the app's `boot()`), so a reboot or power
  off does not lose them. The loop task is on a 30 s watchdog: split long work, or suspend it around a
  flash erase (`disableLoopWDT`).
- Sound: `core/sound.h` (melodies as note tables, synthesiser, night mode); the speaker is I2S
  (`core/sound_device.cpp`).

## Commands

```
pio run                          # build firmware
pio run -t upload                # flash over USB (/dev/ttyACM0)
sim/build.sh && sim/build/bml-sim "open:messages;key:next;shot:msgs"   # screenshots in sim/out/
tests/run.sh                     # host unit tests
python3 tools/tdeck.py shot out.png   # screenshot from the real device over USB
python3 tools/tdeck.py cmd power      # battery, gauge, CPU MHz, last reset reason (6 = task watchdog)
python3 tools/tdeck.py cmd diag       # reset reason, heap/PSRAM low water, last crash backtrace
python3 tools/tdeck.py cmd perf       # where the main loop spent its time since the last call, free heap
python3 tools/tdeck.py cmd "sound 1"  # play ringtone 1-8 (0 = the boot jingle)
```

## Partition table (16 MB)

app0 / app1: 6.25 MB each (OTA A/B), spiffs 3.4 MB (contacts, channels, messages), coredump 64 KB.
