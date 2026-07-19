#pragma once
#include "types.h"

// Returns the UI label for `key` in cfg's language.
// Strings are loaded from romfs:/lang/<code>.lang; missing keys or languages
// fall back to English. The returned pointer is valid until the active language
// changes (i.e. stable within a frame).
const char* uiText(const Config& cfg, const char* key);

// Like uiText, but for text shown on the Switch's SYSTEM keyboard (swkbd), whose
// bundled font has no Hebrew/Arabic/Thai/Devanagari glyphs — those would render as
// tofu boxes. For such UI languages it returns the readable English string; every
// other language is unchanged. Use it for every swkbd header/guide/button label.
const char* uiTextKbd(const Config& cfg, const char* key);

// Reformats a stored "YYYY-MM-DD HH:MM" stamp (nowText()) for display in cfg's
// language, per its datetime_format key. Stamps stay ISO on disk and are only
// reformatted here, so switching language reformats old conversations too and
// no stored byte is ever ambiguous. Returns the input unchanged if it is not in
// that shape (a stamp from some future or older format).
std::string formatTimestamp(const Config& cfg, const std::string& iso);
