#pragma once
#include "types.h"
#include "ui.h"

// ============================================================================
//  APPLICATION — everything the app does once the platform is up: input
//  (buttons and touch), navigation, async results, animation state.
//
//  It talks to the console only through the module headers (keyboard, album,
//  audio, net, store), so the same code also runs in the desktop build used
//  for scripted UI runs and screenshots (tools/hostapp).
// ============================================================================

// After loadConfig() and the renderer: theme, first screen (the privacy
// notice until it was accepted), the model list (cache now, network later).
void appStart(AppState& state);

// One frame of input and state. `down` are the buttons pressed this frame,
// `held` those held; touch comes from SDL's event queue. Returns false once
// the user chose to quit.
bool appFrame(AppState& state, const Fonts& fonts, u64 down, u64 held);

// Picks the palette from config.theme and state.systemDark. Call again when
// either changes.
void applyTheme(AppState& state);

// Waits for the network workers (they hold &state) and saves the chat.
void appStop(AppState& state);
