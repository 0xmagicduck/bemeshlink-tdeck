#!/usr/bin/env bash
# Simulator screenshots of every update screen: sim/out/upd_*.png (run sim/build.sh first).
set -euo pipefail
SIM="$(cd "$(dirname "$0")/../../.." && pwd)/sim/build/bml-sim"
"$SIM" "open:update;wait:300;shot:upd_available;key:prev;key:prev;key:enter;wait:200;shot:upd_notes;key:esc;key:prev;key:enter;shot:upd_channel;key:esc;wait:100;key:enter;wait:100;shot:upd_confirm;key:enter;wait:4000;shot:upd_progress;wait:12000;shot:upd_ready;key:prev;key:enter;wait:300;shot:upd_ready_later"
"$SIM" "wait:15500;shot:upd_auto_toast;open:update;home;wait:300;shot:upd_home_badge;open:update;key:enter;key:enter;wait:2500;key:esc;wait:400;shot:upd_activity"
BML_OTA_SIM=uptodate "$SIM" "open:update;wait:300;shot:upd_uptodate"
BML_OTA_SIM=offline "$SIM" "open:update;wait:300;shot:upd_offline"
BML_OTA_SIM=battery "$SIM" "open:update;wait:300;shot:upd_battery"
BML_OTA_SIM=badsig "$SIM" "open:update;wait:300;shot:upd_badsig"
BML_OTA_SIM=net "$SIM" "open:update;key:enter;key:enter;wait:8000;shot:upd_failed"
BML_OTA_SIM=confirming "$SIM" "open:update;wait:300;shot:upd_confirming"
BML_OTA_SIM=rolledback "$SIM" "wait:200;shot:upd_rollback_toast;open:update;wait:300;shot:upd_rolledback"
"$SIM" "open:update;key:prev;key:enter;key:next;key:enter;wait:300;shot:upd_beta"
