#!/bin/sh
# Builds tests/render_export_window.cpp on Linux and draws the AAFugo windows (terminal, export window, boarding
# pass) as SVG pictures, light and dark, from a
# REAPER session, without REAPER. The pictures land in the given folder (default: ./window-preview).
#   tools/render_export_window.sh <session.rpp> [output folder]
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
out=${2:-window-preview}
mkdir -p "$out"
swell="$here/third_party/reaper-sdk/WDL/swell"

# The test picture: the window's code with the stand-ins of the test, the core library for reading the session,
# and SWELL's function table.
g++ -std=c++17 -O1 -DAAFUGO_DIALOG_TEST -DSWELL_PROVIDED_BY_APP -I"$swell" -o "$out/render_export_window" \
  "$here/tests/render_export_window.cpp" "$here/src/ext/export_dialog.cpp" "$here/src/ext/terminal.cpp" \
  "$here/src/ext/boarding_pass.cpp" "$here/src/ext/session_facts.cpp" "$here/src/ext/targets.cpp" \
  "$here/src/ext/ui_kit.cpp" "$here/src/ext/gfx.cpp" "$here/src/ext/theme.cpp" "$here/src/ext/round.cpp" \
  "$here/src/ext/logo.cpp" "$here/src/ext/fonts.cpp" "$here/src/ext/menu.cpp" "$here/src/ext/log.cpp" \
  "$here/src/core/session.cpp" "$here/src/core/preflight.cpp" "$here/src/core/lanes.cpp" \
  "$here/src/core/rpp_tree.cpp" "$here/src/core/envelope.cpp" "$here/src/core/wav.cpp" "$here/src/core/bytes.cpp" \
  "$here/src/core/files.cpp" "$here/src/core/text.cpp" "$swell/swell-modstub-generic.cpp" -ldl -lpthread

for look in light dark; do
  "$out/render_export_window" "$1" "$out/terminal-$look.svg" "$look" "pt" terminal
  "$out/render_export_window" "$1" "$out/export-$look.svg" "$look" ""
  "$out/render_export_window" "$1" "$out/pass-$look.svg" "$look" "pt linked" pass
done
"$out/render_export_window" "$1" "$out/export-light-protools.svg" light "pt hover:5"
"$out/render_export_window" "$1" "$out/export-dark-menu.svg" dark "menu update linked"
"$out/render_export_window" "$1" "$out/terminal-light-log.svg" light "pt log" terminal
"$out/render_export_window" "$1" "$out/terminal-light-log-serious.svg" light "pt log serious update" terminal
echo "Pictures in $out"
