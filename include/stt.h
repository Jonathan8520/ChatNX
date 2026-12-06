#pragma once
#include "types.h"
#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
//  STT CLIENT — speech-to-text through OVHcloud AI Endpoints (Whisper),
//  anonymous: 2 requests per minute per connection, 60 s of audio at most.
//
//  Sends the WAV (multipart/form-data) and delivers the result through
//  AppState, following the same async pattern as startRequest() in net.cpp.
// ============================================================================

// Starts a transcription job in the background.  The WAV data is moved into
// the thread to avoid copies.  Results land in state.sttResult* fields under
// state.sttMutex.
void startTranscription(AppState& state, std::vector<uint8_t> wavData);
