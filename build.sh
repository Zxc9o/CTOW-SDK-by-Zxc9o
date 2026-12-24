#!/bin/sh
# Build out/winmm.dll (COTW SDK loader). Needs g++-mingw-w64-x86-64-posix + gcc-mingw-w64.
set -e
cd "$(dirname "$0")"
mkdir -p out gen obj
python3 tools/gen_exports.py tools/winmm_exports.txt gen >/dev/null
echo "  cotwsdk_loader_version" >> gen/winmm_exports.def   # marks the COTW loader (HunterX checks it)
CXX=x86_64-w64-mingw32-g++
CC=x86_64-w64-mingw32-gcc
MH=third_party/minhook
IG=third_party/imgui
# MinHook is C
for f in $MH/src/buffer.c $MH/src/hook.c $MH/src/trampoline.c $MH/src/hde/hde64.c; do
  $CC -O2 -c "$f" -I$MH/include -o obj/$(basename "$f" .c).o
done
# miniz (C, inflate for the game's AAF containers)
$CC -O2 -c -DMINIZ_NO_STDIO -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES third_party/miniz/miniz.c -o obj/miniz.o
$CXX -std=c++17 -O2 -DNDEBUG -DHX_WITH_MAIN -shared -o out/winmm.dll \
  src/dllmain.cpp src/main.cpp src/proxy/proxy.cpp src/core/log.cpp src/core/build_id.cpp src/core/game_exe.cpp src/core/modlist.cpp src/core/pattern.cpp src/core/input_state.cpp src/core/toast.cpp src/host/host.cpp src/game/resolve.cpp src/game/game_thread.cpp src/game/game_api.cpp src/game/animals.cpp src/game/weapon.cpp src/core/animal_parse.cpp src/core/hash.cpp src/core/job_queue.cpp src/data/formats.cpp src/data/archive.cpp src/data/rtpc.cpp src/data/furs.cpp \
  src/overlay/dx11_hook.cpp src/overlay/overlay.cpp src/overlay/d3d_runtime.cpp src/overlay/game_input.cpp src/overlay/dinput_block.cpp src/overlay/dinput_filter.cpp \
  $IG/imgui.cpp $IG/imgui_draw.cpp $IG/imgui_tables.cpp $IG/imgui_widgets.cpp \
  $IG/backends/imgui_impl_dx11.cpp $IG/backends/imgui_impl_win32.cpp \
  gen/winmm_stubs.S obj/*.o gen/winmm_exports.def \
  -Isrc -Igen -Iinclude -Ithird_party/miniz -DMINIZ_NO_STDIO -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -I$MH/include -I$IG -I$IG/backends \
  -static -static-libgcc -static-libstdc++ -s -Wl,--enable-stdcall-fixup \
  -luser32 -lgdi32
python3 tools/check_imports.py out/winmm.dll
echo "built out/winmm.dll"
