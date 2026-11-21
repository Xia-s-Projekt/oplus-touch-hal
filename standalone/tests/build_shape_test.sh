#!/usr/bin/env bash
# Build and run the host test of the letter "O" recogniser.
#
# The recogniser has no Android dependency, so it compiles and runs on the
# host. Nothing is written into the ROM tree.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="$ROOT/standalone/build"

mkdir -p "$OUT"

g++ -std=c++17 -O2 -Wall -Wextra \
    -I"$ROOT/src" \
    "$HERE/gesture_shape_test.cpp" "$ROOT/src/GestureShape.cpp" \
    -o "$OUT/gesture_shape_test"

exec "$OUT/gesture_shape_test"
