#pragma once
#include "types.h"

// Returns the UI label for `key` in cfg's language.
// Strings are loaded from romfs:/lang/<code>.lang; missing keys or languages
// fall back to English. The returned pointer is valid until the active language
// changes (i.e. stable within a frame).
const char* uiText(const Config& cfg, const char* key);
