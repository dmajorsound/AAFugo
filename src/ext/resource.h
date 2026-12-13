// AAFUGO - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// Ids of the export window and its controls. The window itself is laid out in aafugo.rc
// (Windows) and in aafugo.rc_mac_dlg (Mac and Linux), which is made from aafugo.rc with
// WDL's swell_resgen.php, so both systems show the same window.

#pragma once

#define IDD_EXPORT 101

#define IDC_FORMAT 1001      // the chosen format, as text
#define IDC_FOLDER 1002      // where the export goes
#define IDC_BROWSE 1003      // "Choose..." opens the folder picker
#define IDC_NAME 1004        // the file name, without its extension
#define IDC_EXT 1005         // the extension shown after the name (.aaf / .dawproject)
#define IDC_EMBED 1006       // audio embedded in the AAF
#define IDC_LINKED 1007      // audio as WAV files next to the AAF
#define IDC_VIDEO 1008       // copy the session's video into the folder
#define IDC_VIDEOINFO 1009   // which video that is (or that there is none)
#define IDC_GUIDE 1010       // the stereo guide mix on top
#define IDC_SUMMARY 1011     // what will be written where
#define IDC_AUDIOLABEL 1012  // "Audio", greyed out for DAWproject
#define IDC_GUIDELABEL 1013  // "Guide", greyed out for DAWproject
