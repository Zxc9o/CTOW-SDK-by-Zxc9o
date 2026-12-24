#!/bin/sh
# All native (Linux) tests + DLL checks. Exit != 0 on any failure.
set -e
cd "$(dirname "$0")"
B=/tmp/cotwsdk_tests; mkdir -p $B
gcc -std=c99 -Wall -Werror -Iinclude tests/test_header.c -o $B/h && $B/h
g++ -std=c++17 -Wall -Werror -x c++ -Iinclude tests/test_header.c -o $B/h2 && $B/h2
g++ -std=c++17 -Wall -Werror tests/test_camera_math.cpp -Isrc -o $B/cm && $B/cm
g++ -std=c++17 -Wall -Werror tests/test_weapon.cpp src/core/hash.cpp -Isrc -o $B/wp && $B/wp
g++ -std=c++17 -O1 -Wall -Werror tests/bl_cli.cpp -Isrc -o $B/blcli && python3 tests/test_ballistics_emu.py $B/blcli
g++ -std=c++17 tests/test_core.cpp src/core/log.cpp src/core/build_id.cpp -Isrc -o $B/core && $B/core
g++ -std=c++17 -pthread tests/test_overlay_logic.cpp src/core/game_exe.cpp -Isrc -o $B/ol && $B/ol
g++ -std=c++17 tests/test_dinput_filter.cpp src/overlay/dinput_filter.cpp -Isrc -o $B/di && $B/di
g++ -std=c++17 tests/test_modlist.cpp src/core/modlist.cpp -Isrc -o $B/ml && $B/ml
g++ -std=c++17 tests/test_pattern.cpp src/core/pattern.cpp -Isrc -o $B/pt && $B/pt
g++ -std=c++17 -pthread tests/test_input_state.cpp src/core/input_state.cpp -Isrc -o $B/is && $B/is
g++ -std=c++17 -pthread tests/test_toast.cpp src/core/toast.cpp -Isrc -o $B/to && $B/to
g++ -std=c++17 -pthread tests/test_job_queue.cpp src/core/job_queue.cpp -Isrc -o $B/jq && $B/jq
g++ -std=c++17 tests/test_animal_parse.cpp src/core/animal_parse.cpp -Isrc -o $B/ap && $B/ap
g++ -std=c++17 tests/test_hash.cpp src/core/hash.cpp -Isrc -o $B/hs && $B/hs
MZ="-DMINIZ_NO_STDIO -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES"
gcc -c -O1 $MZ -x c third_party/miniz/miniz.c -o $B/miniz.o
g++ -std=c++17 -O1 $MZ tests/test_formats.cpp src/data/formats.cpp src/core/hash.cpp $B/miniz.o -Isrc -Ithird_party/miniz -o $B/tf && $B/tf
g++ -std=c++17 -O1 tests/test_furs.cpp src/data/furs.cpp src/data/rtpc.cpp -Isrc -o $B/tfu && $B/tfu
g++ -std=c++17 -O1 tests/test_rtpc.cpp src/data/rtpc.cpp -Isrc -o $B/tr && $B/tr
g++ -std=c++17 tests/test_reserve_watch.cpp -Isrc -o $B/rw && $B/rw
python3 tools/check_host_table.py
python3 tools/check_exports.py out/winmm.dll tools/winmm_exports.txt
python3 tools/check_exports.py out/winmm.dll tools/extra_exports.txt
python3 tools/check_imports.py out/winmm.dll
EXE=${COTW_EXE:-}   # path to theHunterCotW_F.exe for the pattern check (optional)
if [ -n "$EXE" ] && [ -f "$EXE" ]; then python3 tools/sigtools.py check "$EXE" src/game/sigs.inc; else echo "(pattern check skipped: set COTW_EXE to the game exe)"; fi
echo "ALL OK"
