#!/usr/bin/env bash
# Opens every Réglages section: sim/out/set_*.png (run sim/build.sh first). A crash fails the script.
set -euo pipefail
S="$(cd "$(dirname "$0")/../../.." && pwd)/sim/build/bml-sim"
keys=""
for k in 0 1 2 3 4 5 6 7 8 9 10 11; do
  "$S" "open:settings;wait:300;${keys}key:enter;wait:1600;shot:set_$k"
  keys="${keys}key:next;"
done
