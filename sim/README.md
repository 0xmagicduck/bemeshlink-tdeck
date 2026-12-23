# Simulator

`sim/build.sh` compiles `src/ui`, `src/apps` and the `*_sim.cpp` stand-ins with the host compiler and
links LVGL (built once into `~/.cache/bemeshlink-sim`). `sim/build/bml-sim [script]` runs a script and
writes PNG screenshots to `sim/out/`.

Script steps, separated by `;`:

| step | effect |
|------|--------|
| `open:<app>` | open an app |
| `home` | back to the launcher |
| `key:<k>` | `enter`, `esc`/`back`, `next`/`down`, `prev`/`up`, `left`, `right`, `bs`, or one character |
| `type:<text>` | type text on the keyboard |
| `hold:<c>` | long press on one key (accent variants) |
| `tap:x,y` | touch at x,y (320x240) |
| `wait:<ms>` | let timers and animations run |
| `shot:<name>` | write `sim/out/<name>.png` |

`BML_SIM_RECOVERY=1` only renders the storage-failure screen (`sim/out/recovery.png`);
No script: launcher plus every app's first screen. `BML_BOOT_MS=700` stops the boot animation at that
time (the first `shot` shows it); `BML_SET="accent=2,canvas=3"` presets saved integers (theme, home); `BML_MAP_LIVE=1` adds three repeaters just heard to the map's live layer;
`BML_MAP_TRAIL=1` replays the SD card's sample drive as a running wardrive session (a ping every 3 s);
`BML_RADIO_QUIET=1` silences the radio app's traffic and repeaters (empty states), `BML_RADIO_LOCKED=1`
refuses the blank-password login (the link test's password screen) and leaves status requests unanswered; `BML_MAP_ARG` stands in for the map's open argument (`at:50.85,4.35`, `wardrive`).

The stand-ins hold a fixed Brussels scene (contacts, channels, GPS fix, Wi-Fi "Maison"). HTTP requests
are answered from `sim/fixtures/<host>/<path>` (`.post` suffix for POST); anything missing returns 404.
A missing `dir/<key>` falls back to `dir_item`; `net::stream` replays the `.post` fixture a few bytes at a
time, and `BML_SIM_ASK=429:daily` makes it refuse instead.
`mesh_api::sim_emit(event)` plays a mesh event to the listeners (declare it in your `*_sim.cpp`).
