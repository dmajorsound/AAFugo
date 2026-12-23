# AAFugo – Session Export for REAPER

Free REAPER extension by dmajorsound: exports a REAPER session for the mixer, as AAF (Pro Tools,
Nuendo/Cubase, Logic, Resolve/Fairlight) or DAWproject, with a Pre-Flight check, non-audio items
sorted onto their own tracks, a Verified read-back and a Flight Report.

**Status: 0.3.0 beta** – REAPER extension: AAF for Pro Tools and Nuendo / Cubase (embedded or linked audio,
guide mix), DAWproject, *Sort non-audio items*. Every export runs through three windows drawn in the OLAAF look:
the Terminal (destination and Pre-Flight notes), the export window and the boarding pass. Verified read-back and
Flight Report follow.

## What is here
- `src/core` – C++ core, without REAPER: reads the REAPER session (rpp_tree, session, lanes, envelope, wav),
  Pre-Flight list (preflight), non-audio sorting (nonaudio), AAF writer (aaf and aaf_*, compound_file),
  DAWproject writer (dawproject, zip).
- `src/ext` – the REAPER extension (reaper_aafugo.dylib / .dll). One file per job: entry point (main), actions and
  menu (actions, extension_menu), the export step by step (export_flow, render, video), sorting (sort_items),
  the windows (terminal, export_dialog, boarding_pass, built from ui_kit, gfx and theme), the destinations
  (targets), the log (log), updates (update, http).
- `tools/render_export_window.sh` – draws the windows as SVG pictures without REAPER, to check the layout.
- `src/cli` – `aafugo-cli`, the export without REAPER, for testing.
- `prototype/` – the Python format prototype (AAF via pyaaf2, DAWproject, FCPXML, Flight Report
  PDF) that the C++ code follows. The DAWproject content of both is the same; only the indentation of
  folder tracks differs.
- `installer/mac_dmg` – background of the Mac disk image (same layout as OLAAF).

## Build
    cmake -S . -B build && cmake --build build
    build/aafugo-cli Session.rpp out/

License: GNU GPL v2 or later.
