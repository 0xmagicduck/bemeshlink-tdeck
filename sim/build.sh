#!/usr/bin/env bash
# Builds the desktop simulator. LVGL is compiled once into a cache shared by every worktree.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LVGL="${LVGL_DIR:-}"
if [ -z "$LVGL" ]; then
  for c in "$ROOT/.pio/libdeps/tdeck_plus/lvgl" "$HOME/Work/bemeshlink-tdeck/.pio/libdeps/tdeck_plus/lvgl"; do
    [ -f "$c/lvgl.h" ] && LVGL="$c" && break
  done
fi
[ -n "$LVGL" ] || { echo "LVGL not found: run 'pio pkg install' once or set LVGL_DIR" >&2; exit 1; }
CACHE="${BML_SIM_CACHE:-$HOME/.cache/bemeshlink-sim}"
HASH=$(cat "$ROOT/include/lv_conf.h" "$LVGL/library.json" | sha1sum | cut -c1-12)
LIB="$CACHE/liblvgl-$HASH.a"
CFLAGS="-O1 -g -I$ROOT/include -I$LVGL -DLV_CONF_INCLUDE_SIMPLE"
if [ ! -f "$LIB" ]; then
  echo "building LVGL into $LIB (once)" >&2
  OBJ="$CACHE/obj-$HASH"; mkdir -p "$OBJ"
  find "$LVGL/src" -name '*.c' | xargs -P "$(nproc)" -I{} sh -c 'o="$1/$(echo "$2" | sha1sum | cut -c1-16).o"; gcc '"$CFLAGS"' -c "$2" -o "$o"' _ "$OBJ" {}
  ar rcs "$LIB.tmp" "$OBJ"/*.o && mv "$LIB.tmp" "$LIB"
fi
mkdir -p "$ROOT/sim/build" "$ROOT/sim/out"
SRCS=$(find "$ROOT/src/ui" "$ROOT/src/apps" -name '*.cpp' ! -name '*_device.cpp'; find "$ROOT/src/core" -name '*_sim.cpp'; find "$ROOT/src/apps" -name '*_sim.cpp' 2>/dev/null; echo "$ROOT/src/core/battery.cpp" "$ROOT/src/core/sound.cpp")
SRCS=$(echo "$SRCS" | sort -u)
VERSION=$(cat "$ROOT/VERSION")
g++ -std=gnu++17 -O1 -g -Wall -Wno-unused-function -Wno-missing-field-initializers \
  -I"$ROOT/include" -I"$ROOT/src" -I"$LVGL" -DLV_CONF_INCLUDE_SIMPLE -DBML_SIM=1 \
  -DBML_VERSION="\"$VERSION\"" -DBML_GIT_REV="\"sim\"" -DSIM_DIR="\"$ROOT/sim\"" \
  -DBML_FONT_DIR="\"$ROOT/src/ui/fonts\"" \
  -Wl,--wrap=lv_label_set_text -Wl,--wrap=lv_label_set_text_fmt -Wl,--wrap=lv_span_set_text \
  $SRCS "$ROOT/sim/main_sim.cpp" "$LIB" -lm -o "$ROOT/sim/build/bml-sim"
echo "$ROOT/sim/build/bml-sim"
