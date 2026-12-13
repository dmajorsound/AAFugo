<p align="center">
<picture>
<source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo-dark.png">
<img src="https://raw.githubusercontent.com/dmajorsound/olAAF/main/installer/mac_ui/logo.png" alt="dmajorsound" width="200">
</picture>
</p>

<h2 align="center">AAFUGO</h2>
<p align="center"><i>Session Export for Reaper</i></p>

AAFUGO hands a REAPER session to the mixer.

**Beta 0.2.5** – fix: a fade that overlaps a crossfade in REAPER (for example a short item with a crossfade at its start and a fade-out over its whole length) is now shortened so that it fits next to the crossfade. Pro Tools turned such a fade into a hard cut before ("improperly constructed audio dissolve; substituting a cut"). Pre-Flight tells you which fades were shortened. Since 0.2.4: every export opens a small **export window** first: choose the **folder** and the **file name**, **embedded or linked audio** (linked: mono BWF files in *<name> Audio Files* next to the AAF), **copy the video** along, and the **guide mix** on or off. The **stereo guide mix** ends exactly with the video, to the sample. Pro Tools track names keep umlauts and their .L/.R endings whole. The AAF opens in Pro Tools and Nuendo. Everything is in **Extensions › dmajorsound › AAFUGO** (shared with OLAAF):
- **Export AAF for Pro Tools…** and **Export AAF for Nuendo / Cubase…** – audio embedded, fades and crossfades, clip gain, track volume and pan including automation, BWF timecode, the item channel modes (mono, left, right, reverse). Stereo goes out as mono pairs NAME.L / NAME.R, the way Pro Tools and Nuendo exchange it. Plugins are listed as comments.
- Items with take FX, pitch or playrate can be rendered first (your session stays as it is).
- **Export DAWproject…** – Nuendo/Cubase 14+, Studio One, Bitwig, with folders, plugins and colors.
- **Sort non-audio items onto their own tracks** – MIDI, video and empty items go onto NON-AUDIO tracks (one undo step).
- **Read manual** – opens the online manual.
- **Updates:** when a new version is out, the AAFUGO menu shows it (with a dot) and downloads and opens the installer.

By default everything goes into the folder *AAFUGO export* next to your project. The boarding-pass dialog, the Verified stamp and the Flight Report follow in the next version.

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
