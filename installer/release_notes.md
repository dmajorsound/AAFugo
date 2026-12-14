<p align="center">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo-dark.png">
<img src="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo.png" alt="dmajorsound" width="200">
</picture>
</p>

<h2 align="center">AAFUGO</h2>
<p align="center"><i>Session Export for Reaper</i></p>

AAFUGO hands a REAPER session to the mixer.

**Beta 0.3.0** – the new AAFUGO windows, drawn in the OLAAF look (System, Dark or Light: click the AAFUGO mark). Every export now starts in the **Terminal**: a departures board with the destinations (Pro Tools AAF, Nuendo / Cubase AAF, DAWproject), your session's start timecode as the gate, the session's facts and the Pre-Flight notes. **Check in** opens the **export window**: pick the tracks, embedded or linked audio, render or keep items with take FX, pitch or playrate, the guide mix, the video copy, the folder and the file name. At the end a **boarding pass** shows what went out: tracks, clips, fades, crossfades and clip gains on board, the files written, and **Show in Finder**. AAFUGO also keeps a **log**: serious problems blink red in the footer, and a click saves the log or opens a mail to support@dmajorsound.com (nothing is sent without you). From 0.2.5: a fade that overlaps a crossfade is shortened to fit, so Pro Tools no longer turns it into a hard cut. Everything is in **Extensions › dmajorsound › AAFUGO** (shared with OLAAF):
- **Export AAF for Pro Tools…** and **Export AAF for Nuendo / Cubase…** – audio embedded, fades and crossfades, clip gain, track volume and pan including automation, BWF timecode, the item channel modes (mono, left, right, reverse). Stereo goes out as mono pairs NAME.L / NAME.R, the way Pro Tools and Nuendo exchange it. Plugins are listed as comments.
- Items with take FX, pitch or playrate can be rendered first (your session stays as it is).
- **Export DAWproject…** – Nuendo/Cubase 14+, Studio One, Bitwig, with folders, plugins and colors.
- **Sort non-audio items onto their own tracks** – MIDI, video and empty items go onto NON-AUDIO tracks (one undo step).
- **Read manual** – opens the online manual.
- **Updates:** when a new version is out, the AAFUGO menu shows it (with a dot) and downloads and opens the installer.

By default everything goes into the folder *AAFUGO export* next to your project. The Verified stamp (reading the AAF back) and the Flight Report follow in a later version.

### Download
- **Mac** (Apple Silicon and Intel): `AAFUGO-VERSION-mac.dmg` below
- **Windows** (64-bit): `AAFUGO-VERSION-win64.exe` below

### Install
1. Quit REAPER first.
2. **Mac:** open the .dmg and double-click **Install AAFUGO**. **Windows:** open the installer. Click through; it puts AAFUGO into the REAPER UserPlugins folder.
3. Start REAPER and open **Extensions → dmajorsound → AAFUGO → Export AAF for Pro Tools…** (or Nuendo / Cubase)

### Uninstall
- **Mac:** quit REAPER, open the .dmg and double-click **Uninstall AAFUGO** (also below as `AAFUGO-VERSION-mac-uninstall.pkg`).
- **Windows:** quit REAPER, open `AAFUGO-VERSION-win64-uninstall.exe` and click through. Or **Settings → Apps → Installed apps → AAFUGO → Uninstall**.

> [!CAUTION]
> **Mac: "Install AAFUGO can't be opened"**
>
> The installer is free and not signed by Apple, so macOS asks once:
> 1. Click **Done** in the warning.
> 2. Double-click **Blocked? Open Privacy & Security** in the .dmg window, scroll down and click **Open Anyway**.
> 3. Double-click **Install AAFUGO** again and choose **Open**.

> [!CAUTION]
> **Windows: "Windows protected your PC" (SmartScreen)**
>
> The installer is not signed by Microsoft.
> 1. Click **More info**.
> 2. Click **Run anyway**.
>
> If your browser blocks the download, choose **Keep** in the download list.

V VERSION, developed with AI assistance · [dmajorsound.com](https://dmajorsound.com)
