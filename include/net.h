#pragma once
#include "types.h"
#include <string>

// ============================================================================
//  AI CLIENT — chat and image requests, on detached threads.
// ============================================================================

// Starts a chat request in the background. Non-empty imagePath => vision.
void startRequest(AppState& state, const std::string& imagePath = {});

// Routes a plain text turn: classifies image intent, then either generates an
// image or answers as chat. Used for keyboard and voice input.
void startSmartRequest(AppState& state);

// Same, but against a specific conversation's history (used when a voice result
// arrives after the user has switched to another chat). No-op if it was deleted.
void startSmartRequestFor(AppState& state, const std::string& convId);

// Downloads the free-model catalog (GET /models) in the background. The
// result lands in state.catalogFetched / catalogReady for the main thread,
// which keeps it and writes the cache. No-op while a fetch is running.
void startCatalogFetch(AppState& state);

// Maps a NetError code to a localized, human-readable message (the service's own
// error text, when short, is appended in parentheses). MAIN THREAD ONLY: it
// calls uiText(), whose tables must not be touched from a worker thread.
std::string netErrorText(const Config& cfg, NetError code, const std::string& apiDetail = {});
