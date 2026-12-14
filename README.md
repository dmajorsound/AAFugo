# AAFUGO – Session Export for REAPER

Free REAPER extension by dmajorsound: exports a REAPER session for the mixer, as AAF (Pro Tools,
Nuendo/Cubase, Logic, Resolve/Fairlight) or DAWproject, with a Pre-Flight check, non-audio items
sorted onto their own tracks, a Verified read-back and a Flight Report.

**Status: 0.3.0 beta** – REAPER extension: AAF for Pro Tools and Nuendo / Cubase (embedded or linked audio,
guide mix), DAWproject, *Sort non-audio items*. Every export runs through three windows drawn in the OLAAF look:
the Terminal (destination and Pre-Flight notes), the export window and the boarding pass. Verified read-back and
Flight Report follow.

## What is here
- `src/core` – C++ core: reads the REAPER session (tracks, folders, items, fades, crossfades,
  item gain, takes, colors, plugins), Pre-Flight list, non-audio sorting, DAWproject writer.
- `src/ext` – the REAPER extension (reaper_aafugo.dylib / .dll): menu and export flow (main), the windows
  (ui_kit, terminal, export_dialog, boarding_pass), the log (log), updates (update).
- `tools/render_export_window.sh` – draws the windows as SVG pictures without REAPER, to check the layout.
- `src/cli` – `aafugo-cli`, the export without REAPER, for testing.
- `prototype/` – the Python format prototype (AAF via pyaaf2, DAWproject, FCPXML, Flight Report
  PDF) that the C++ code follows. The DAWproject output of both is byte-identical.
- `installer/mac_dmg` – background of the Mac disk image (same layout as OLAAF).

## Build
    cmake -S . -B build && cmake --build build
    build/aafugo-cli Session.rpp out/

License: GNU GPL v2 or later.
