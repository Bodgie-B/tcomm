#!/usr/bin/env bash
# Builds the panel for a web page (sim/web_main.cpp) with Emscripten, twice (WebAssembly inside one
# JavaScript file, and plain JavaScript), and puts both into docs/model/TComm-3D.html, its touch demo.
# Needs emsdk (https://emscripten.org), installed once; EMSDK points at it (default ~/AppData/Local/emsdk).
# If Python says it can't find em++.py, Windows is redirecting AppData for the app that runs this: set EMSDK to
# the real folder, under AppData/Local/Packages/.../LocalCache/Local/emsdk.
# Run from the firmware folder in Git Bash:  bash tools/build_web.sh [output.js]
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=${1:-sim/out/tcomm_web.js}
EMSDK=${EMSDK:-$LOCALAPPDATA/emsdk}
EMBIN="$EMSDK/upstream/emscripten"
export EM_CONFIG="$EMSDK/.emscripten"
EMCC=("python" "$EMBIN/emcc.py")
EMXX=("python" "$EMBIN/em++.py")
W="$(pwd)/sim/out/web-build"   # inside the project: Windows redirects some app folders under AppData
export EMBIN W   # the xargs workers below need them
mkdir -p "$W/lvobj" "$W/fontobj" "$(dirname "$OUT")"

SRC=tcomm/src
INC=(-I "$SRC" -I libraries -I libraries/lvgl)
OPT=(-O2)

# LVGL once
if [ ! -f "$W/liblvgl.a" ] || [ libraries/lv_conf.h -nt "$W/liblvgl.a" ]; then
  rm -f "$W"/lvobj/*.o
  (cd libraries/lvgl/src && find . -name "*.c" -not -path "./demos/*" -not -path "./examples/*") > "$W/lvlist.txt"

  # eight at a time: each emcc start costs a second or two on Windows
  xargs -P 8 -I{} sh -c 'f="{}"; o="$W/lvobj/$(echo "${f#./}" | sed "s|/|_|g; s|\.c$|.o|")"; python "$EMBIN/emcc.py" -O2 -w -I libraries -I libraries/lvgl -c "libraries/lvgl/src/$f" -o "$o"' < "$W/lvlist.txt"
  (cd "$W/lvobj" && ls *.o > ../lvobjs.rsp && python "$EMBIN/emar.py" rcs ../liblvgl.a @../lvobjs.rsp)   # a list file: too many names for one Windows command line
fi

ls "$SRC"/ui/fonts/*.c | xargs -P 8 -I{} sh -c 'f="{}"; o="$W/fontobj/$(basename "${f%.c}").o"; [ -f "$o" ] && [ "$o" -nt "$f" ] || python "$EMBIN/emcc.py" -O2 -w -I tcomm/src -I libraries -I libraries/lvgl -c "$f" -o "$o"'


# The sources once, eight at a time (all of them again each run: no header tracking here), then two links:
# WebAssembly, and the same as plain JavaScript for a browser or page that refuses WebAssembly.
# ss_host.cpp is the panel's screensaver host (ESP only; it builds as an empty stub here).
export SRC
rm -rf "$W/obj"; mkdir -p "$W/obj"
ls sim/web_main.cpp "$SRC"/core/*.cpp "$SRC"/app/controller.cpp "$SRC"/app/demo.cpp "$SRC"/gfx/*.cpp "$SRC"/ui/*.cpp | \
  xargs -P 8 -I{} sh -c 'python "$EMBIN/em++.py" -std=c++17 -O2 -w -I "$SRC" -I libraries -I libraries/lvgl -c "{}" -o "$W/obj/$(echo "{}" | tr / _).o"'
LINK=("$W"/obj/*.o "$W"/fontobj/*.o "$W/liblvgl.a" "${OPT[@]}" -sMODULARIZE=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432
  -sSTACK_SIZE=1048576 -sENVIRONMENT=web
  -sEXPORTED_FUNCTIONS=_web_init,_web_step,_web_touch,_web_frame,_web_demo -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP16)
JS="${OUT%.js}_js.js"
"${EMXX[@]}" "${LINK[@]}" -sEXPORT_NAME=TCommPanel -sSINGLE_FILE=1 -sSINGLE_FILE_BINARY_ENCODE=0 -o "$OUT" & A=$!
"${EMXX[@]}" "${LINK[@]}" -sEXPORT_NAME=TCommPanelJS -sWASM=0 -o "$JS" & B=$!
wait $A; wait $B
ls -l "$OUT" "$JS"
python -I tools/pack_web.py docs/model/TComm-3D.html "$OUT" "$JS"
