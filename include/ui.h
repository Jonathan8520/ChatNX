#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "types.h"
#include "gfx.h"  // FontChain

// Font set: one chain per size. Each chain carries the Nintendo shared fonts
// (Latin/Japanese, Chinese Simplified/Traditional, Korean) plus the bundled Noto
// Sans faces (Arabic, Hebrew, Thai, Devanagari and the Latin gaps) as fallbacks,
// and renders every string with per-glyph fallback — no need to pick a font per
// UI language anymore.
struct Fonts {
    FontChain body;   // 22 px
    FontChain small;  // 16 px
};

// Draws the whole application for the current state.
void renderApp(SDL_Renderer* renderer, const Fonts& fonts,
               SDL_Texture* qrTexture, AppState& state);

// Queues a transient toast (auto-hides after a short delay). `color` tints the
// left stripe/border; pass Theme::error / success / accentCyan / warning.
void showToast(AppState& state, const std::string& text, SDL_Color color);

// ---- Touch hit-tests (screen coordinates 1280x720) -----------------------
// Geometry is defined once (namespace Layout) and shared between rendering
// and these hit-tests: no desynchronized magic numbers.
int uiHitConversation(const AppState& state, int ty);  // conversation index or -1
int uiHitOption(int ty);                               // option index 0..5 or -1
int uiHitModel(int ty);                                // model index or -1
int uiHitImageEngine(int ty);                          // image-engine index or -1
int uiHitLanguage(const AppState& state, int ty);      // language index or -1
int uiHitScreenshot(const AppState& state, int tx, int ty); // screenshot index or -1
int uiHitGallery(const AppState& state, int tx, int ty);    // gallery image index or -1
int uiHitChatImage(const AppState& state, const FontChain& font, int tx, int ty);  // message index or -1
