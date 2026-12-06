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
// The merge is the point. Providers want alternating roles, and some silently
// glue a run of same-role messages into one WITH NO SEPARATOR (seen with 1.x), so
// "chien", "hry", "stp" reach the model as "chienhrystp" and it answers the
// gibberish rather than the question. Such runs are routine here: a failed
// request leaves the user's message followed by an error bubble, and dropping
// those bubbles (the API rejects the role) leaves the retries adjacent. Joining
// them with a newline keeps the text readable.
//
// Only ONE picture is ever sent: the latest user turn that carries one keeps
// it; every older user picture becomes the note "[screenshot sent earlier]"
// appended to its turn. kilo-auto/free rejects a whole request if any message
// holds an image, and the history re-sends up to 16 turns, so without this one
// screenshot early in a chat would break every later text question. (A
// generated image on an assistant turn is never sent as bytes either; it is
// described as text when the body is built.)
//
// The turn that keeps its image also keeps its own slot: its content is a
// block array, which does not concatenate with a plain string.
std::vector<Message> apiHistory(const std::vector<Message>& history, size_t maxTurns);

// Index of the latest user turn holding a picture (path or bytes), or -1: the
// only one whose bytes the request needs, so the only file the main thread reads.
int latestUserImage(const std::vector<Message>& history);

// True if some turn will be sent with image bytes, i.e. the request must go to
// a model that reads images.
bool carriesImage(const std::vector<Message>& turns);

// The note that replaces an older screenshot (not translated: it is for the model).
inline constexpr const char* EARLIER_SCREENSHOT_NOTE = "[screenshot sent earlier]";
