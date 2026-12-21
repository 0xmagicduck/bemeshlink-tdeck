#!/usr/bin/env bash
# Simulator scenes for the wardrive app: sim/build.sh first, PNGs land in sim/out/wd_*.png.
# The simulated drive moves at 9 m/s; BML_WD flags are documented in wardrive_mesh_sim.cpp.
# Live view focus order: card, primary, [Arrêter], results, repeaters, settings.
set -euo pipefail
S="$(cd "$(dirname "$0")/../../.." && pwd)/sim/build/bml-sim"
"$S" "open:wardrive;shot:wd_idle"
"$S" "open:wardrive;key:enter;wait:2500;shot:wd_listen;wait:7000;shot:wd_disc;wait:9000;shot:wd_cooldown;wait:12000;shot:wd_move"
"$S" "open:wardrive;key:enter;wait:200000;shot:wd_drive;key:next;key:next;key:enter;shot:wd_results;key:esc;key:next;key:next;key:next;key:next;key:enter;shot:wd_settings;key:next;key:next;key:next;key:next;key:next;wait:400;shot:wd_settings2;key:next;key:next;wait:300;shot:wd_settings3"
"$S" "open:wardrive;key:enter;wait:100000;key:r;wait:300;shot:wd_repeaters"
"$S" "open:wardrive;key:enter;wait:22000;key:p;wait:500;shot:wd_manual;key:next;key:next;key:enter;wait:300;shot:wd_manual_results"
"$S" "open:wardrive;key:enter;wait:100000;key:next;key:enter;wait:300;shot:wd_stop;key:enter;wait:1500;shot:wd_summary;key:esc;wait:300;shot:wd_ended"
"$S" "open:wardrive;key:next;key:next;key:next;key:enter;wait:300;key:prev;key:prev;key:prev;key:enter;wait:300;shot:wd_qr"
# dist 500 m, then the road back: the timed pings fall where the way out was measured
BML_WD=back "$S" "open:wardrive;key:next;key:next;key:next;key:enter;wait:200;key:enter;key:enter;wait:200;key:esc;wait:200;key:enter;wait:190000;shot:wd_covered"
BML_WD=nofix "$S" "open:wardrive;key:enter;wait:1500;shot:wd_nofix"
BML_WD=parked "$S" "open:wardrive;key:enter;wait:60000;shot:wd_parked"
BML_WD=offline "$S" "open:wardrive;key:enter;wait:120000;shot:wd_offline;key:next;key:enter;wait:300;key:enter;wait:1500;shot:wd_offline_summary"
BML_WD=quiet "$S" "open:wardrive;key:enter;wait:30000;shot:wd_quiet;key:r;wait:300;shot:wd_quiet_repeaters;home;wait:500;shot:wd_home_bar"
BML_WD=quiet "$S" "open:wardrive;key:enter;wait:40000;key:next;key:enter;wait:300;key:enter;wait:1500;shot:wd_quiet_summary;key:esc;wait:300;shot:wd_quiet_ended"
"$S" "open:wardrive;key:next;key:enter;shot:wd_results_empty"
