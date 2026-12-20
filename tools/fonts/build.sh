#!/usr/bin/env bash
# Regenerates the LVGL fonts in src/ui/fonts/ from pinned upstream sources (all SIL OFL 1.1):
#   Archivo (variable, wght 100-900, wdth 62-125)  google/fonts ofl/archivo
#   B612 Mono                                      google/fonts ofl/b612mono
#   Noto Emoji (monochrome, variable wght)         google/fonts ofl/notoemoji
#   FontAwesome 5 subset shipped with LVGL         LV_SYMBOL_* glyphs + ui::icon extras
# Needs: curl, uvx (fonttools), npx (lv_font_conv). Output is committed; run this only to change fonts.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="$ROOT/src/ui/fonts"
CACHE="$HERE/.cache"
mkdir -p "$CACHE" "$OUT"

GF=https://github.com/google/fonts/raw/ba5b6e57f9ba58c967fbe54dafb5eaa12fcc77c9/ofl
fetch() {   # url file sha256
  if [ ! -f "$CACHE/$2" ]; then curl -fsSL -o "$CACHE/$2.tmp" "$1" && mv "$CACHE/$2.tmp" "$CACHE/$2"; fi
  echo "$3  $CACHE/$2" | sha256sum -c --quiet -
}
fetch "$GF/archivo/Archivo%5Bwdth,wght%5D.ttf" Archivo.ttf 0e094a7d3c7c4c25cf1310c4b30014f1dae9332220b1c2c88f4fa996f0b05053
fetch "$GF/b612mono/B612Mono-Regular.ttf" B612Mono-Regular.ttf b98cb96cc8a6206dae08c063d60902df7e6d40f86139ebdb97256704253c9c69
fetch "$GF/notoemoji/NotoEmoji%5Bwght%5D.ttf" NotoEmoji.ttf de6c18832938afc99caf132b39d6a30a19bac7f2e812e28db2535b4608d27551

LVGL="${LVGL_DIR:-}"
for c in "$ROOT/.pio/libdeps/tdeck_plus/lvgl" "$HOME/Work/bemeshlink-tdeck/.pio/libdeps/tdeck_plus/lvgl"; do
  [ -z "$LVGL" ] && [ -f "$c/lvgl.h" ] && LVGL="$c"
done
[ -n "$LVGL" ] || { echo "LVGL not found: run 'pio pkg install' once or set LVGL_DIR" >&2; exit 1; }
FA="$LVGL/scripts/built_in_font/FontAwesome5-Solid+Brands+Regular.woff"

FT() { uvx --from fonttools --with brotli fonttools "$@"; }
CONV() { npx -y lv_font_conv@1.5.3 "$@"; }

# Static instances of the variable fonts.
inst() {   # src out axes...
  local src=$1 out=$2; shift 2
  [ -f "$CACHE/$out" ] || FT varLib.instancer -q "$CACHE/$src" "$@" -o "$CACHE/$out"
}
inst Archivo.ttf archivo-500.ttf wght=500 wdth=100
inst Archivo.ttf archivo-650.ttf wght=650 wdth=100
inst Archivo.ttf archivo-700.ttf wght=700 wdth=100
inst Archivo.ttf archivo-clock.ttf wght=600 wdth=88
inst NotoEmoji.ttf emoji-500.ttf wght=500

# Text: Basic Latin, Latin-1, Latin Extended-A, dashes/quotes/bullets/ellipsis, per mille, guillemets,
# euro, arrows, minus, approx, <= >=. French narrow no-break space U+202F borrows the thin space.
TEXT="0x20-0x7E,0xA0-0x17F,0x2009,0x2010-0x2027,0x2030,0x2039-0x203A,0x20AC,0x2190-0x2195,0x2212,0x2248,0x2264-0x2265,0x2009=>0x202F"
# LVGL's LV_SYMBOL_* set (lvgl/scripts/built_in_font/built_in_font_gen.py) ...
SYMS="61441,61448,61451,61452,61453,61457,61459,61461,61465,61468,61473,61478,61479,61480,61502,61507,61512,61515,61516,61517,61521,61522,61523,61524,61543,61544,61550,61552,61553,61556,61559,61560,61561,61563,61587,61589,61636,61637,61639,61641,61664,61671,61674,61683,61724,61732,61787,61931,62016,62017,62018,62019,62020,62087,62099,62212,62189,62810,63426,63650"
# ... plus the ui::icon extras (FontAwesome 5 code points, see src/ui/ui.h).
ICONS="0xF007,0xF0C0,0xF075,0xF086,0xF1D8,0xF7C0,0xF519,0xF3C5,0xF4D7,0xF14E,0xF023,0xF09C,0xF186,0xF185,0xF012,0xF292,0xF1FA,0xF0F3,0xF005,0xF084,0xF2F1,0xF1DE,0xF542,0xF029,0xF002,0xF118,0xF1B9,0xF554,0xF05A,0xF059,0xF017,0xF1DA,0xF0C2,0xF004,0xF3E5,0xF141,0xF142,0xF2DB,0xF0AC,0xF0C1,0xF0E7,0xF2C9,0xF7BF,0xF09E,0xF3ED,0xF234,0xF05E,0xF058,0xF057,0xF05B,0xF124,0xF024,0xF201,0xF01C"

# Emoji: every code point listed in emoji.txt, plus zero-width VS16/VS15/ZWJ/skin tones so sequences
# sent by phones do not show placeholder boxes.
EMOJI=$(python3 - "$HERE/emoji.txt" <<'PY'
import sys
cps = []
for line in open(sys.argv[1], encoding="utf-8"):
    if line.startswith("#") or not line.strip():
        continue
    cps += [hex(ord(e)) for e in line.split()]
print(",".join(cps))
PY
)
ZW="0x200D,0xFE0F,0x200D=>0xFE0E,0x200D=>0x1F3FB,0x200D=>0x1F3FC,0x200D=>0x1F3FD,0x200D=>0x1F3FE,0x200D=>0x1F3FF"

COMMON=(--bpp 4 --format lvgl --no-compress --force-fast-kern-format --lv-include lvgl.h)
# C++ (so the simulator, which compiles src/ui/**/*.cpp, picks them up). `const` at namespace scope
# has internal linkage in C++, so each font is declared extern before its definition.
emit() {   # name size fallback args...
  local name=$1 size=$2 fb=$3; shift 3
  local fbopt=(); [ "$fb" != - ] && fbopt=(--lv-fallback "$fb")
  CONV "${COMMON[@]}" --size "$size" "${fbopt[@]}" --lv-font-name "$name" "$@" -o "$OUT/$name.cpp.tmp"
  sed -i "s|^const lv_font_t $name = {|extern const lv_font_t $name;\nconst lv_font_t $name = {|" "$OUT/$name.cpp.tmp"
  grep -q "^extern const lv_font_t $name;" "$OUT/$name.cpp.tmp"
  mv "$OUT/$name.cpp.tmp" "$OUT/$name.cpp"
  echo "$name: $(grep -c 'adv_w' "$OUT/$name.cpp") glyphs"
}
text() {   # name size ttf fallback
  emit "$1" "$2" "$4" --font "$CACHE/$3" -r "$TEXT" --font "$FA" -r "$SYMS,$ICONS"
}

emit bml_emoji_14 14 - --font "$CACHE/emoji-500.ttf" -r "$EMOJI,$ZW"
emit bml_emoji_20 20 - --font "$CACHE/emoji-500.ttf" -r "$EMOJI,$ZW"
text bml_archivo_12 12 archivo-500.ttf bml_emoji_14
text bml_archivo_12b 12 archivo-700.ttf bml_emoji_14
text bml_archivo_14 14 archivo-500.ttf bml_emoji_14
text bml_archivo_14b 14 archivo-650.ttf bml_emoji_14
text bml_archivo_18 18 archivo-650.ttf bml_emoji_20
text bml_archivo_28 28 archivo-650.ttf bml_emoji_20
# Clock and hero figures: digits and the few signs that go with them.
emit bml_archivo_56 56 - --font "$CACHE/archivo-clock.ttf" -r "0x20,0x25,0x2B-0x3A,0xB0,0x2212"
emit bml_b612_12 12 bml_archivo_12 --font "$CACHE/B612Mono-Regular.ttf" -r "0x20-0x7E,0xA0-0xFF,0x2026,0x2190-0x2193"

# Picker table, kept in step with the emoji font.
python3 - "$HERE/emoji.txt" "$OUT/emoji_set.cpp" <<'PY'
import sys
cats = []
for line in open(sys.argv[1], encoding="utf-8"):
    if line.startswith("## "):
        cats.append((line[3:].strip(), []))
    elif line.strip() and not line.startswith("#"):
        cats[-1][1].extend(line.split())
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write("// Generated by tools/fonts/build.sh from tools/fonts/emoji.txt. Do not edit.\n")
    f.write('#include "ui/fonts/emoji_set.h"\n\nnamespace ui {\n')
    for i, (_, ems) in enumerate(cats):
        f.write("static const char* const k_cat%d[] = {%s};\n" % (i, ", ".join('"%s"' % e for e in ems)))
    f.write("const EmojiCategory EMOJI_CATEGORIES[] = {\n")
    for i, (name, ems) in enumerate(cats):
        f.write('  {"%s", "%s", k_cat%d, %d},\n' % (name, ems[0], i, len(ems)))
    f.write("};\nconst int EMOJI_CATEGORY_COUNT = %d;\n}  // namespace ui\n" % len(cats))
PY
echo "fonts written to $OUT"
