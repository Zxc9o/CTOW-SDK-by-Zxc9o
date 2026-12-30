#!/bin/sh
# Checks the zips in dist/ from the outside: unpack each into an empty folder, check what's inside, build the DevKit
# examples from the DevKit alone (mingw script + CMake with the mingw toolchain), check winmm.dll. Prints DIST OK.
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/.*COTWSDK_VERSION "\(.*\)".*/\1/p' src/version.h)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
has() { [ -e "$1" ] || fail "missing $1"; }

# no research files, repo files, or personal paths in any zip. Extra private words (user names...) can be listed, one
# regex per line, in tools/.private_patterns (git-ignored, never shipped).
PRIV='C:\\Users\\|SteamLibrary\\steamapps'
[ -f tools/.private_patterns ] && PRIV="$PRIV|$(grep -v '^$' tools/.private_patterns | paste -sd'|')"
for zf in dist/*.zip; do
  L=$(unzip -Z1 "$zf")
  echo "$L" | grep -E '(^|/)(\.git|\.superpowers|tests/data|obj|out|research|dist)/' && fail "$zf has repo/research files"
  echo "$L" | grep -E '\.(ee|tab|arc|blo|bl|bin|ppm|log)$' && fail "$zf has game data / logs"
  echo "$L" | grep -iE 'thsdk|thehuntersdk' && fail "$zf has TheHunterSDK files"
  mkdir -p "$T/x" && unzip -q -o "$zf" -d "$T/x"
  if grep -rIl -iE "$PRIV" "$T/x" | grep -v -e test_overlay_logic.cpp; then fail "$zf has personal paths"; fi
  rm -rf "$T/x"
done

# players
mkdir "$T/sdk" && unzip -q "dist/COTW_SDK_$V.zip" -d "$T/sdk"
for f in winmm.dll "COTW SDK README.txt" LICENSE.txt THIRD_PARTY_NOTICES.txt "cotwsdk_mods/put mods here.txt"; do has "$T/sdk/$f"; done
[ "$(ls "$T/sdk" | wc -l)" = 5 ] || fail "player zip has extra files: $(ls "$T/sdk")"
python3 - "$T/sdk/winmm.dll" <<'PY'
import sys, pefile
pe = pefile.PE(sys.argv[1])
ex = [e.name.decode() for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name]
assert len(ex) == 210 and 'cotwsdk_loader_version' in ex, len(ex)
ok = {'kernel32.dll','user32.dll','advapi32.dll','gdi32.dll','d3d11.dll','dxgi.dll','d3dcompiler_47.dll','msvcrt.dll',
      'shell32.dll','ole32.dll','imm32.dll','dwmapi.dll','ws2_32.dll','version.dll','shlwapi.dll','bcrypt.dll','ntdll.dll'}
imp = sorted({i.dll.decode().lower() for i in pe.DIRECTORY_ENTRY_IMPORT})
bad = [d for d in imp if d not in ok and not d.startswith('api-ms-win-')]
assert not bad, bad
print('OK winmm.dll: 210 exports, imports', imp)
PY

# DevKit: build the examples from the zip alone
mkdir "$T/dk" && unzip -q "dist/COTW_SDK_DevKit_$V.zip" -d "$T/dk"
DK="$T/dk/COTW_SDK_DevKit_$V"
for f in include/cotwsdk.h third_party/imgui/imgui.h third_party/imgui/LICENSE.txt examples/hello/hello.cpp \
         examples/apitest/apitest.cpp examples/aimtest/aimtest.cpp examples/CMakeLists.txt docs/MODDING.md LICENSE \
         README.md CHANGELOG.md THIRD_PARTY_NOTICES.txt; do has "$DK/$f"; done
grep -q "Dear ImGui" "$DK/THIRD_PARTY_NOTICES.txt" || fail "DevKit notices"
grep -qE "MinHook|miniz" "$DK/THIRD_PARTY_NOTICES.txt" && fail "DevKit notices list code that isn't in it"
unzip -Z1 "dist/COTW_SDK_DevKit_$V.zip" | grep -iqE '\.(sh|bat|cmd|ps1|exe|dll|zip|7z|rar)$' && fail "DevKit has scripts/binaries/archives (Nexus quarantines those)"
cp examples/build_examples.sh "$T/build_examples.sh"   # the repo script, run on the DevKit tree
(cd "$DK" && mkdir -p examples && cp "$T/build_examples.sh" examples/ && sh examples/build_examples.sh >/dev/null) || fail "DevKit mingw build"
has "$DK/out/mods/hello/hello.dll"; has "$DK/out/mods/apitest/apitest.dll"
cat > "$T/mingw.cmake" <<'EOF'
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
EOF
cmake -S "$DK/examples" -B "$T/cb" -DCMAKE_TOOLCHAIN_FILE="$T/mingw.cmake" -DCMAKE_BUILD_TYPE=Release >/dev/null || fail "cmake configure"
cmake --build "$T/cb" -j2 >/dev/null || fail "cmake build"
has "$T/cb/hello/hello.dll"; has "$T/cb/hello/mod.json"; has "$T/cb/apitest/apitest.dll"; has "$T/cb/aimtest/aimtest.dll"
python3 - "$T/cb/hello/hello.dll" "$T/cb/apitest/apitest.dll" <<'PY'
import sys, pefile
for p in sys.argv[1:]:
    pe = pefile.PE(p)
    ex = [e.name.decode() for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name]
    assert 'cotwsdk_mod_init' in ex, (p, ex)
    imp = {i.dll.decode().lower() for i in pe.DIRECTORY_ENTRY_IMPORT}
    assert not [d for d in imp if 'libstdc' in d or 'libgcc' in d or 'winpthread' in d], (p, imp)
print('OK DevKit examples build (script + CMake), export cotwsdk_mod_init, no mingw runtime DLLs')
PY

# HunterX
HZ=$(ls dist/HunterX-*-COTW.zip)
mkdir "$T/hx" && unzip -q "$HZ" -d "$T/hx"
for f in hunterx_cotw.dll mod.json README.txt THIRD_PARTY_NOTICES.txt hx_assets/icons.ttf hx_assets/photo.rgba hx_assets/noto_sans_sc.ttf hx_assets/noto_sans_sc_500.ttf hx_assets/noto_sans_sc_OFL.txt; do has "$T/hx/cotwsdk_mods/hunterx/$f"; done
HV=$(echo "$HZ" | sed 's/.*HunterX-\(.*\)-COTW.zip/\1/')
grep -q "\"version\": \"$HV\"" "$T/hx/cotwsdk_mods/hunterx/mod.json" || fail "mod.json version != $HV"
grep -q "\"dll\": \"hunterx_cotw.dll\"" "$T/hx/cotwsdk_mods/hunterx/mod.json" || fail "mod.json dll"
grep -q "v$HV" "$T/hx/cotwsdk_mods/hunterx/README.txt" && grep -q "COTW SDK by Zxc9o 0.10.1" "$T/hx/cotwsdk_mods/hunterx/README.txt" || fail "HunterX README versions"
grep -q '@[A-Z]*@' "$T/hx/cotwsdk_mods/hunterx/README.txt" && fail "README placeholder left"
[ -e "$T/hx/cotwsdk_mods/hunterx/configs" ] && fail "HunterX zip has configs"
grep -q QuasarUI "$T/hx/cotwsdk_mods/hunterx/THIRD_PARTY_NOTICES.txt" || fail "HunterX notices: TheHunterSDK header license"
grep -q "Noto Sans SC" "$T/hx/cotwsdk_mods/hunterx/THIRD_PARTY_NOTICES.txt" || fail "HunterX notices: Noto Sans SC"
[ "$(ls "$T/hx")" = cotwsdk_mods ] || fail "HunterX zip top folder must be cotwsdk_mods"
strings -el "$T/hx/cotwsdk_mods/hunterx/hunterx_cotw.dll" | grep -q "$HV" || strings "$T/hx/cotwsdk_mods/hunterx/hunterx_cotw.dll" | grep -q "$HV" || fail "dll version"

grep -q "HunterX $HV" dist/nexus_hunterx_update.txt || fail "Nexus HunterX text has another version"
grep -q "$V" "$DK/CHANGELOG.md" || fail "CHANGELOG has no $V entry"

# source
mkdir "$T/src" && unzip -q "dist/cotwsdk-$V-source.zip" -d "$T/src"
S="$T/src/cotwsdk-$V"
for f in LICENSE README.md include/cotwsdk.h src/dllmain.cpp build.sh third_party/minhook/LICENSE.txt; do has "$S/$f"; done
[ -e "$S/docs/superpowers" ] && fail "source has docs/superpowers"
[ -e "$S/docs/2026-12-15-hunterx-sdk-design.md" ] && fail "source has the private design doc"
echo "DIST OK"
