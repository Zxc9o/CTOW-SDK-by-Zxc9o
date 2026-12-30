#!/bin/sh
# Builds the release zips into dist/:
#   COTW_SDK_<v>.zip          players: winmm.dll + cotwsdk_mods\ + README
#   COTW_SDK_DevKit_<v>.zip   modders: header, ImGui, examples, docs
#   HunterX-<hv>-COTW.zip     HunterX for the COTW SDK (cotwsdk_mods\hunterx\)
#   cotwsdk-<v>-source.zip    the public source (what goes to GitHub)
set -e
cd "$(dirname "$0")/.."
HX=${HUNTERX_DIR:-$(pwd)/../hunterx}   # the HunterX source folder
V=$(sed -n 's/.*COTWSDK_VERSION "\(.*\)".*/\1/p' src/version.h)
HV=$(sed -n 's/^#define HX_VERSION "\(.*\)"/\1/p' "$HX/hunterx.cpp" | head -1)   # the first one is the COTW build
MINV=0.10.1   # the COTW SDK this HunterX asks for
[ -n "$V" ] && [ -n "$HV" ] || { echo "version not found"; exit 1; }
./build.sh >/dev/null
sh examples/build_examples.sh >/dev/null
(cd "$HX" && ./build_cotw.sh >/dev/null)
rm -rf dist && mkdir -p dist/stage
S=dist/stage
z() { (cd "$S/$1" && zip -qrX "../../$2" .); }   # zip a staged folder's contents

# ---- players ----
P=$S/sdk; mkdir -p "$P/cotwsdk_mods"
cp out/winmm.dll "$P/"
cp README.md "$P/COTW SDK README.txt"
cp LICENSE "$P/LICENSE.txt"
cp THIRD_PARTY_NOTICES.txt "$P/"
printf 'Put mods here, one folder each, for example cotwsdk_mods\\hunterx\\\r\n' > "$P/cotwsdk_mods/put mods here.txt"
z sdk "COTW_SDK_$V.zip"

# ---- DevKit ----
D=$S/devkit/COTW_SDK_DevKit_$V; mkdir -p "$D/third_party/imgui" "$D/docs"
cp -r include examples "$D/"
rm -f "$D/examples/build_examples.sh"   # Nexus quarantines archives with scripts in them
for f in imgui.cpp imgui.h imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp imgui_internal.h imconfig.h \
         imstb_rectpack.h imstb_textedit.h imstb_truetype.h LICENSE.txt; do cp third_party/imgui/$f "$D/third_party/imgui/"; done
cp docs/MODDING.md "$D/docs/"
cp README.md CHANGELOG.md LICENSE "$D/"
awk '/^miniz|^MinHook/{exit} {print}' THIRD_PARTY_NOTICES.txt | sed '$d' > "$D/THIRD_PARTY_NOTICES.txt"  # ImGui only
(cd "$S/devkit" && zip -qrX "../../COTW_SDK_DevKit_$V.zip" .)

# ---- HunterX ----
H=$S/hunterx/cotwsdk_mods/hunterx; mkdir -p "$H"   # extract into the game folder (mod managers too)
cp "$HX/out/hunterx_cotw.dll" "$HX/mod_files_cotw/mod.json" "$H/"
cp -r "$HX/mod_files/hx_assets" "$H/"
cp tools/release/hunterx_README.txt "$H/README.txt"
cp tools/release/hunterx_THIRD_PARTY_NOTICES.txt "$H/THIRD_PARTY_NOTICES.txt"
sed -i "s/@HV@/$HV/g; s/@V@/$MINV/g" "$H/README.txt"
(cd "$S/hunterx" && zip -qrX "../../HunterX-$HV-COTW.zip" .)

# ---- public source ----
git archive --format=tar HEAD | tar -x -C "$S" --one-top-level=src_tmp
rm -rf "$S/src_tmp/docs/superpowers" "$S/src_tmp/docs/2026-12-15-hunterx-sdk-design.md"
# third-party code: only what the build uses, plus each library's license (full upstream copies stay out of the source)
( cd "$S/src_tmp/third_party/imgui" && keep=" ./imgui.cpp ./imgui.h ./imgui_draw.cpp ./imgui_tables.cpp ./imgui_widgets.cpp \
    ./imgui_internal.h ./imgui_demo.cpp ./imconfig.h ./imstb_rectpack.h ./imstb_textedit.h ./imstb_truetype.h ./LICENSE.txt \
    ./backends/imgui_impl_dx11.cpp ./backends/imgui_impl_dx11.h ./backends/imgui_impl_win32.cpp ./backends/imgui_impl_win32.h "
  find . -type f | while read -r f; do case "$keep" in *" $f "*) ;; *) rm -f "$f" ;; esac; done
  find . -type d -empty -delete )
( cd "$S/src_tmp/third_party/minhook" && find . -type f ! -path './include/*' ! -path './src/*' ! -name 'LICENSE.txt' ! -name 'AUTHORS.txt' -delete
  find . -type d -empty -delete )
mv "$S/src_tmp" "$S/cotwsdk-$V"
(cd "$S" && zip -qrX "../cotwsdk-$V-source.zip" "cotwsdk-$V")

# ---- GitHub: the public source as one clean commit (no private history), as a git bundle ----
G=$S/git; mkdir -p "$G" && (cd "$G" && unzip -q "../../cotwsdk-$V-source.zip" && cd "cotwsdk-$V" && git init -q -b main &&
  git add -A && git -c user.name=Zxc9o -c user.email=Zxc9o@users.noreply.github.com commit -qm "COTW SDK $V" &&
  git bundle create -q "../../../cotwsdk-$V.bundle" HEAD main)
cp tools/release/nexus_sdk_page.txt tools/release/nexus_hunterx_update.txt dist/

rm -rf "$S"
ls -l dist
