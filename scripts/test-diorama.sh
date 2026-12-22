#!/bin/bash
# Builds and runs the diorama's table tests on the Mac.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/artifacts/test-diorama"

mkdir -p "$OUT"
clang -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    -I "$ROOT/app/ios" \
    "$ROOT/app/ios/SohDiorama.c" "$ROOT/app/ios/SohDioramaPlayer.c" "$ROOT/app/ios/SohDioramaHands.c" \
    "$ROOT/tests/diorama/SohDioramaTest.c" \
    -o "$OUT/SohDioramaTest"
"$OUT/SohDioramaTest"
