#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "types.h"

// Font set: regular + small, with Unicode fallback (CJK, Arabic, etc.).
struct Fonts {
    TTF_Font* body     = nullptr;
    TTF_Font* small    = nullptr;
    TTF_Font* uniBody  = nullptr;
    TTF_Font* uniSmall = nullptr;
};

// Draws the whole application for the current state.
void renderApp(SDL_Renderer* renderer, const Fonts& fonts,
               SDL_Texture* qrTexture, AppState& state);

// ---- Touch hit-tests (screen coordinates 1280x720) -----------------------
// Geometry is defined once (namespace Layout) and shared between rendering
// and these hit-tests: no desynchronized magic numbers.
int uiHitConversation(const AppState& state, int ty);  // conversation index or -1
int uiHitOption(int ty);                               // option index 0..5 or -1
int uiHitModel(int ty);                                // model index or -1
int uiHitLanguage(const AppState& state, int ty);      // language index or -1
