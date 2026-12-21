<p align="center">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo-dark.png">
<img src="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo.png" alt="dmajorsound" width="200">
</picture>
</p>

<h2 align="center">AAFugo</h2>
<p align="center"><i>Session Export for Reaper</i></p>

AAFugo hands a REAPER session to the mixer.

**Beta 0.3.1** – fixes from the first days with 0.3.0: long session and file names no longer get cut off (they are shortened in the middle with "…", the mouse shows them whole), the same for the Announcements; a muted or trimmed video item now counts as the session's video, so **Copy the video along** works; **Add folder levels to the tracks** can always be clicked for an AAF; the item counts stand in one column; smaller buttons, a wider name field, and on the Mac the windows open at their normal size again.

**Beta 0.3.0** – the new AAFugo windows, drawn in the OLAAF look (System, Dark or Light: click the AAFugo mark). Every export now starts in the **Terminal**: a departures board with the destinations (Pro Tools AAF, DaVinci Resolve AAF, Others AAF for Nuendo/Cubase, Audition, Logic etc., DAWproject), your session's start timecode as the gate, the session's facts and the Pre-Flight notes. **Check in** opens the **export window**: pick the tracks, embedded or linked audio, render or keep items with take FX, pitch or playrate, the guide mix, the video copy, the folder and the file name. At the end a **boarding pass** shows what went out: tracks, clips, fades, crossfades and clip gains on board, the files written, and **Show in Finder**. AAFugo also keeps a **log**: serious problems blink red in the footer, and a click saves the log or opens a mail to support@dmajorsound.com (nothing is sent without you). From 0.2.5: a fade that overlaps a crossfade is shortened to fit, so Pro Tools no longer turns it into a hard cut. Everything is in **Extensions › dmajorsound › AAFugo** (shared with OLAAF):
- **Export AAF for Pro Tools…** and **Export AAF for Others (Nuendo/Cubase, Audition, Logic etc.)…** – audio embedded, fades and crossfades, clip gain, track volume and pan including automation, BWF timecode, the item channel modes (mono, left, right, reverse). Stereo goes out as mono pairs NAME.L / NAME.R, the way Pro Tools and Nuendo exchange it. Plugins are listed as comments.
- **Export AAF for DaVinci Resolve…** – new: Fairlight ignores track volume in an AAF, so this AAF puts the track volume and its automation onto the clips as clip gain. Pan does not travel into Resolve; set it there by hand (Pre-Flight reminds you).
- **Add folder levels to the tracks** – new option in the export window (off by default): an AAF has no folders, so each folder's level can be added into its tracks, like a VCA.
- Items with take FX, pitch or playrate can be rendered first (your session stays as it is).
- **Export DAWproject…** – Nuendo/Cubase 14+, Studio One, Bitwig, with folders, plugins and colors.
- **Sort non-audio items onto their own tracks** – MIDI, video and empty items go onto NON-AUDIO tracks (one undo step).
- **Read manual** – opens the online manual.
- **Updates:** when a new version is out, the AAFugo menu shows it (with a dot) and downloads and opens the installer.

By default everything goes into the folder *AAFugo export* next to your project. The Verified stamp (reading the AAF back) and the Flight Report follow in a later version.

### Download
- **Mac** (Apple Silicon and Intel): `AAFugo-VERSION-mac.dmg` below
- **Windows** (64-bit): `AAFugo-VERSION-win64.exe` below

### Install
1. Quit REAPER first.
2. **Mac:** open the .dmg and double-click **Install AAFugo**. **Windows:** open the installer. Click through; it puts AAFugo into the REAPER UserPlugins folder.
3. Start REAPER and open **Extensions → dmajorsound → AAFugo → Export AAF for Pro Tools…** (or DaVinci Resolve, or Others)

### Uninstall
- **Mac:** quit REAPER, open the .dmg and double-click **Uninstall AAFugo** (also below as `AAFugo-VERSION-mac-uninstall.pkg`).
- **Windows:** quit REAPER, open `AAFugo-VERSION-win64-uninstall.exe` and click through. Or **Settings → Apps → Installed apps → AAFugo → Uninstall**.

> [!CAUTION]
> **Mac: "Install AAFugo can't be opened"**
>
> The installer is free and not signed by Apple, so macOS asks once:
> 1. Click **Done** in the warning.
> 2. Double-click **Blocked? Open Privacy & Security** in the .dmg window, scroll down and click **Open Anyway**.
> 3. Double-click **Install AAFugo** again and choose **Open**.

> [!CAUTION]
> **Windows: "Windows protected your PC" (SmartScreen)**
>
> The installer is not signed by Microsoft.
> 1. Click **More info**.
> 2. Click **Run anyway**.
>
> If your browser blocks the download, choose **Keep** in the download list.

V VERSION, developed with AI assistance · [dmajorsound.com](https://dmajorsound.com)
