#pragma once
#include "types.h"
#include <string>

// ============================================================================
//  AI CLIENT — chat and image requests, on detached threads.
// ============================================================================

// Every turn is ONE chat request offering the generate_image tool: the model
// either answers, or asks for a drawing that is then generated.

// Starts the request for the current conversation, with a screenshot attached
// to this very turn (the capture flow).
void startRequest(AppState& state, const std::string& imagePath = {});

// Same, for a plain turn (keyboard and voice input).
void startSmartRequest(AppState& state);

// Same, but against a specific conversation's history (used when a voice result
// arrives after the user has switched to another chat). No-op if it was deleted.
void startSmartRequestFor(AppState& state, const std::string& convId);

// Downloads the free-model catalog (GET /models) in the background. The
// result lands in state.catalogFetched / catalogReady for the main thread,
// which keeps it and writes the cache. No-op while a fetch is running.
void startCatalogFetch(AppState& state);

// Quitting: every transfer in progress gives up at once (and any started
// later), so the workers end without waiting for their timeouts.
void netCancelAll();
bool netCancelled();

// Maps a NetError code to a localized, human-readable message (the service's own
// error text, when short, is appended in parentheses). MAIN THREAD ONLY: it
// calls uiText(), whose tables must not be touched from a worker thread.
// ImageCooldown reads "Next free image in N s" with N = `seconds`.
std::string netErrorText(const Config& cfg, NetError code, const std::string& apiDetail = {},
                         int seconds = 0);
