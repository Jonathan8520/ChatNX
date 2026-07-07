#pragma once
#include "types.h"

// Returns the UI label for `key` in cfg's language.
// The interface is translated into 8 languages; the rest fall back to English.
const char* uiText(const Config& cfg, const char* key);
