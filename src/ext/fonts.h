// AAFugo - session export for REAPER
// Copyright (C) 2026 dmajorsound. Licensed under the GNU GPL v2 or later.
//
// The UI fonts, embedded in the extension and registered for this process only, so AAFugo looks the same on
// Mac and Windows: Mulish for text, Red Hat Mono for timecodes, numbers and file names. They are the same
// files OLAAF embeds (third_party/aafugo-fonts, made from the originals by OLAAF's tools/make_fonts.py: text
// Regular 400 / Bold = SemiBold 600, mono Regular = Medium 500); tools/embed_fonts.py turns them into
// fonts_data.cpp.

#pragma once

namespace aafugo {

// Returns the face name to pass to CreateFont, for text or (mono) for timecodes and numbers. The embedded
// fonts are registered on first use; if that fails, a system font is returned.
const char *uiFontFace(bool mono);

}  // namespace aafugo
