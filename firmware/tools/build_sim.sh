#!/usr/bin/env bash
# Builds the host tests and the screenshot simulator with the WinLibs GCC, runs both, and writes
# PNGs of every scenario to docs/screens and the sounds to docs/sounds (ringtones in their own folder).
# Run from the firmware folder in Git Bash:  bash tools/build_sim.sh
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd)
GB="$LOCALAPPDATA/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin"
export PATH="$GB:$PATH"
H="$LOCALAPPDATA/tcomm/host"
mkdir -p "$H/lvobj" "$H/fontobj" docs/screens docs/sounds/ringtones sim/out

SRC=tcomm/src
INC=(-I "$SRC" -I libraries -I libraries/lvgl)

# LVGL once (the demos and examples aren't needed)
if [ ! -f "$H/liblvgl.a" ] || [ libraries/lv_conf.h -nt "$H/liblvgl.a" ]; then  # rebuilt when lv_conf.h changes
  rm -f "$H"/lvobj/*.o
  (cd libraries/lvgl/src && find . -name "*.c" -not -path "./demos/*" -not -path "./examples/*") | while read -r f; do
    o="$H/lvobj/$(echo "${f#./}" | sed 's|/|_|g; s|\.c$|.o|')"
    gcc -O1 -w -I libraries -I libraries/lvgl -c "libraries/lvgl/src/$f" -o "$o"
  done
  ar rcs "$H/liblvgl.a" "$H"/lvobj/*.o
fi

# Host tests (core and controller)
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" tests/test_core.cpp "$SRC"/core/*.cpp "$SRC"/app/controller.cpp \
  "$SRC"/app/demo.cpp -o "$H/tests.exe"
"$H/tests.exe" docs/sounds

# The danger-cold icicles drawn strip by strip against the old 800 x 100 picture (memory audit 2026-11-21)
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" tests/test_icicles.cpp "$SRC"/ui/art.cpp "$SRC"/ui/board_art.cpp \
  "$SRC"/ui/theme.cpp "$SRC"/gfx/canvas.cpp "$SRC"/core/*.cpp -o "$H/test_icicles.exe"
"$H/test_icicles.exe"

# The comfort chart's outline: the fit of the comfort edges to the survey's answers (Mike, 2026-12-10)
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" tests/test_comfort_fit.cpp "$SRC"/core/*.cpp -o "$H/test_comfort_fit.exe"
"$H/test_comfort_fit.exe"

# The upstairs screen picture: the TQ65 codec and the part formats (Mike, 2026-12-15)
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" tests/test_screen_shot.cpp "$SRC"/core/*.cpp -o "$H/test_screen_shot.exe"
"$H/test_screen_shot.exe"

# The ESP32-C6 gateway's logic, with the panels' own wire-format code
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" -I ../gateway/gateway-c6/src ../gateway/tests/test_gateway.cpp \
  ../gateway/gateway-c6/src/gw/*.cpp "$SRC"/core/protocol.cpp "$SRC"/core/events.cpp "$SRC"/core/civil.cpp \
  "$SRC"/core/voice_proto.cpp -o "$H/test_gateway.exe"
"$H/test_gateway.exe"

# Voice notes (docs/voice-notes/DESIGN.md): every tests/test_voice_*.cpp (test_voice_main.cpp runs them),
# the core files, and the C6's VoiceSession once it exists; then the golden vectors' Python checks
VS=()
if [ -f ../gateway/gateway-c6/src/gw/voice_session.cpp ]; then VS=(../gateway/gateway-c6/src/gw/voice_session.cpp); fi
g++ -std=c++17 -O1 -g -Wall -Wextra -I "$SRC" -I ../gateway/gateway-c6/src tests/test_voice_*.cpp "$SRC"/core/*.cpp \
  ${VS[@]+"${VS[@]}"} -o "$H/test_voice.exe"
"$H/test_voice.exe" tests/vectors
python -I -B -m unittest discover -s tests -p "test_voice_*.py"

# Fonts are C
for f in "$SRC"/ui/fonts/*.c; do
  gcc -O1 -w "${INC[@]}" -c "$f" -o "$H/fontobj/$(basename "${f%.c}").o"
done

g++ -std=c++17 -O1 -g -Wall -Wextra "${INC[@]}" sim/sim_main.cpp "$SRC"/core/*.cpp "$SRC"/app/controller.cpp \
  "$SRC"/app/demo.cpp "$SRC"/gfx/*.cpp "$SRC"/ui/*.cpp "$H"/fontobj/*.o "$H/liblvgl.a" -o "$H/sim.exe"
mkdir -p sim/out/sheets  # sheets of strips: not 800 x 480
"$H/sim.exe" sim/out
python -P tools/raw2png.py sim/out/sheets/strips.rgb docs/screens/strips_holidays.png 800 $((70 * 17))
for f in sim/out/*.rgb; do
  python -P tools/raw2png.py "$f" "docs/screens/$(basename "${f%.rgb}").png"
done

# The forecast icons on their own, in each light
g++ -std=c++17 -O1 -Wall -Wextra -I "$SRC" sim/icon_sheet.cpp "$SRC"/gfx/*.cpp "$SRC"/ui/art.cpp \
  "$SRC"/ui/board_art.cpp "$SRC"/ui/theme.cpp -o "$H/icon_sheet.exe"
mkdir -p sim/out/icons  # not sim/out itself: the screens loop above takes every .rgb there as 800 x 480
size=$("$H/icon_sheet.exe" sim/out/icons/forecast_icons.rgb)
python -P tools/raw2png.py sim/out/icons/forecast_icons.rgb docs/screens/forecast_icons.png $size
echo "screens in docs/screens"
