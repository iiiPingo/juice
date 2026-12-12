#!/bin/sh
# Linux checks (needs g++ and libgdiplus): the look/layout tests, then the render pictures into $1 (default /tmp/juice-renders).
set -e
cd "$(dirname "$0")/.."
out=${1:-/tmp/juice-renders}
mkdir -p "$out"
g++ -std=c++17 -O1 -Wall -Isrc tests/look_test.cpp src/gfx.cpp src/look.cpp src/glyphs.cpp src/view.cpp -lgdiplus -pthread -o "$out/look_test"
"$out/look_test"
g++ -std=c++17 -O1 -Wall -Isrc tests/render.cpp src/gfx.cpp src/look.cpp src/glyphs.cpp src/view.cpp -lgdiplus -pthread -o "$out/render"
"$out/render" "$out"
