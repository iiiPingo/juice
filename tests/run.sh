#!/bin/sh
# Linux checks (needs g++ and libgdiplus): the look and widget tests.
set -e
cd "$(dirname "$0")/.."
out=${1:-/tmp/juice-tests}
mkdir -p "$out"
g++ -std=c++17 -O1 -Wall -Isrc tests/look_test.cpp src/gfx.cpp src/look.cpp src/glyphs.cpp src/ui.cpp src/view.cpp -lgdiplus -pthread -o "$out/look_test"
"$out/look_test"
