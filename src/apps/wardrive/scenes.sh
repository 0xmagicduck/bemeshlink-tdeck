#!/usr/bin/env bash
# Simulator scenes for the wardrive app: sim/build.sh first, PNGs land in sim/out/wd_*.png.
# The simulated drive moves at 9 m/s; BML_WD flags are documented in wardrive_mesh_sim.cpp.
set -euo pipefail
S="$(cd "$(dirname "$0")/../../.." && pwd)/sim/build/bml-sim"
"$S" "open:wardrive;shot:wd_idle"
"$S" "open:wardrive;key:enter;wait:2500;shot:wd_listen;wait:7000;shot:wd_disc;wait:9000;shot:wd_cooldown;wait:12000;shot:wd_move"
"$S" "open:wardrive;key:enter;wait:200000;shot:wd_drive;key:next;key:next;key:enter;shot:wd_results;key:esc;key:next;key:next;key:next;key:enter;shot:wd_settings;key:next;key:next;key:next;key:next;key:next;wait:400;shot:wd_settings2;key:next;key:enter;wait:300;shot:wd_settings3"
"$S" "open:wardrive;key:enter;wait:20000;key:next;key:enter;wait:300;shot:wd_stop;key:enter;wait:3000;shot:wd_ended"
BML_WD=nofix "$S" "open:wardrive;key:enter;wait:1500;shot:wd_nofix"
BML_WD=offline "$S" "open:wardrive;key:enter;wait:120000;shot:wd_offline"
BML_WD=quiet "$S" "open:wardrive;key:enter;wait:30000;shot:wd_quiet;home;wait:500;shot:wd_home_bar"
"$S" "open:wardrive;key:next;key:enter;shot:wd_results_empty"
