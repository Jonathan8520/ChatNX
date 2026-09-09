#pragma once
#include "types.h"
#include <vector>

// ============================================================================
//  HISTORY SHAPING — turning the UI's message list into API-ready turns.
//  Pure logic, no I/O and no globals, so it is covered by tests/ on the host.
// ============================================================================

// Drops the UI-only "error" bubbles, merges consecutive turns that share a role,
// and keeps the last `maxTurns` of what remains — in that order, so the budget
// counts real conversational turns rather than being spent on dropped bubbles.
//
// The merge is the point. Providers behind Puter want alternating roles and
// silently glue a run of same-role messages into one WITH NO SEPARATOR, so
// "chien", "hry", "stp" reach the model as "chienhrystp" and it answers the
// gibberish rather than the question. Such runs are routine here: a failed
// request leaves the user's message followed by an error bubble, and dropping
// those bubbles (the API rejects the role) leaves the retries adjacent. Joining
// them with a newline keeps the text readable.
//
// A turn carrying an image keeps its own slot: its content is a block array,
// which does not concatenate with a plain string.
std::vector<Message> apiHistory(const std::vector<Message>& history, size_t maxTurns);
