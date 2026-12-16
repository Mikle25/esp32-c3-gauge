#!/usr/bin/env bash
# Запуск native-тестов без PlatformIO: g++ + Unity (https://github.com/ThrowTheSwitch/Unity).
#   UNITY_DIR=/path/to/Unity tools/run_native_tests.sh [имя_теста ...]
# С PlatformIO то же самое делает:  pio test -e native
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
UNITY_DIR="${UNITY_DIR:-$HOME/Unity}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

tests=("$@")
if [ ${#tests[@]} -eq 0 ]; then
  for d in "$ROOT"/test/test_*/; do tests+=("$(basename "$d")"); done
fi

fail=0
for t in "${tests[@]}"; do
  echo "=== $t"
  g++ -std=gnu++11 -Wall -Wextra -Wno-unused-parameter -fno-rtti \
      -I"$ROOT/lib/gauge_core/src" -I"$UNITY_DIR/src" \
      "$ROOT/test/$t/test_main.cpp" "$ROOT"/lib/gauge_core/src/gauge_core/*.cpp "$UNITY_DIR/src/unity.c" \
      -o "$OUT/$t" -lm
  "$OUT/$t" || fail=1
done
exit $fail
