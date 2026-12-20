#!/usr/bin/env bash
# Host unit tests: every tests/test_*.cpp is compiled with g++ against src/ and run.
# A test is a plain main() that returns non-zero (or aborts on assert) on failure.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/sim/build/tests"; mkdir -p "$OUT"
fail=0
for t in "$ROOT"/tests/test_*.cpp; do
  [ -e "$t" ] || continue
  name=$(basename "$t" .cpp)
  # A test lists the extra sources it needs on a line "// SOURCES: src/apps/x/y.cpp ..."
  extra=$(sed -n 's|^// SOURCES:||p' "$t" | tr ' ' '\n' | sed "/^$/d; s|^|$ROOT/|")
  if g++ -std=gnu++17 -O0 -g -fsanitize=address,undefined -I"$ROOT/src" -I"$ROOT/include" -DBML_TEST=1 \
       "$t" $extra -o "$OUT/$name" && "$OUT/$name"; then
    echo "ok   $name"
  else
    echo "FAIL $name"; fail=1
  fi
done
exit $fail
