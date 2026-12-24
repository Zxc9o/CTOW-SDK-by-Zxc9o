#!/bin/sh
# Builds the example mods with mingw-w64: out/mods/<id>/{<id>.dll, mod.json}
set -e
cd "$(dirname "$0")/.."
IG=third_party/imgui
for m in hello apitest aimtest; do
  mkdir -p out/mods/$m
  x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -shared -o out/mods/$m/$m.dll examples/$m/$m.cpp \
    $IG/imgui.cpp $IG/imgui_draw.cpp $IG/imgui_tables.cpp $IG/imgui_widgets.cpp \
    -Iinclude -I$IG -static -static-libgcc -static-libstdc++ -s
  cp examples/$m/mod.json out/mods/$m/mod.json
  echo "built out/mods/$m"
done
