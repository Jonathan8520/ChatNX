#pragma once
#include <SDL2/SDL.h>
#include <string>

// ============================================================================
//  IMAGE GENERATION — Pollinations Classic API: one GET, no account, no key.
//
//  Pure helpers (host-tested); net.cpp does the request. The service draws a
//  768x768 JPEG with a small "pollinations.ai" mark, one image at a time per
//  connection, at least 45 s apart (HTTP 402 + Retry-After beyond that).
// ============================================================================

// The request URL for `prompt`: capped at 500 bytes (never mid-character)
// before percent-encoding, 768x768, the given seed (a new one per picture, or
// the service returns its cached image for a repeated prompt).
std::string pollinationsUrl(const std::string& prompt, unsigned seed);

// ".jpg" or ".png" from the file's magic bytes; "" when it is neither. The
// service sends JPEG today, but the bytes decide, not an assumption.
std::string extensionForImageBytes(const std::string& bytes);

// Whole seconds until `readyAt` (rounded up), 0 once it has passed. Both are
// SDL_GetTicks() values; the difference is taken as signed, so the 49-day
// wrap of a 32-bit tick count does not turn "just passed" into "49 days".
int secondsUntil(Uint32 now, Uint32 readyAt);
