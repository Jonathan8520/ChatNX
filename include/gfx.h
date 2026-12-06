#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string>
#include <vector>
#include "types.h"

// ============================================================================
//  GRAPHICS PRIMITIVES — text, anti-aliased rounded rectangles, button glyphs,
//  the focus ring.
// ============================================================================

// An ordered list of fonts sharing the same size. Text is rendered with
// per-glyph fallback: for each character the first font in the chain that
// actually provides the glyph is used (see gfx.cpp). fonts[0] is the primary
// font — it defines the baseline metrics and the texture-cache identity.
struct FontChain {
    std::vector<TTF_Font*> fonts;  // primary first, then fallbacks
    TTF_Font* primary() const { return fonts.empty() ? nullptr : fonts.front(); }
};

// `alpha` (0-255) fades the whole string uniformly; 255 is the opaque default.
void drawText(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
              int x, int y, SDL_Color c, Uint8 alpha = 255);

// Draws `text` truncated on the right with an ellipsis if it exceeds maxWidth (pixels).
void drawTextEllipsized(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                        int x, int y, int maxWidth, SDL_Color c);

// True when the text's base direction is right-to-left (Arabic, Hebrew, ...).
bool textIsRTL(const std::string& text);

// Draws text inside the [leftX, rightX] span. When `rtl` the line is pinned to
// the right edge (correct for Arabic/Hebrew); otherwise it starts at leftX.
void drawTextAligned(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                     int leftX, int rightX, int y, SDL_Color c, bool rtl, Uint8 alpha = 255);

// Same, with the direction auto-detected from the text itself. Use for UI labels
// that turn RTL only in some languages (headers, wrapped instruction lines).
void drawTextRTL(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                 int leftX, int rightX, int y, SDL_Color c, Uint8 alpha = 255);

std::vector<std::string> wrapText(const FontChain& font, const std::string& text, int maxWidth);

// Fallback-aware pixel metrics (drop-in replacement for TTF_SizeUTF8).
// w and/or h may be null.
void measureText(const FontChain& font, const std::string& text, int* w, int* h);

void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c);
void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);
void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);

// True if some font of the chain has a glyph for this codepoint.
bool chainHasGlyph(const FontChain& chain, Uint32 cp);

// Controller buttons, drawn with the console's own glyphs (the NintendoExt
// shared font). Where that font is missing (a desktop build, an emulator
// without it) a plain letter in a disc stands in.
enum class Btn { A, B, X, Y, L, R, ZL, ZR, Plus, Minus };
// Width the glyph takes at this font size; draw it with its top at y.
int  buttonGlyphWidth(const FontChain& font, Btn b);
void drawButtonGlyph(SDL_Renderer* renderer, const FontChain& font, Btn b, int x, int y, SDL_Color c);

// The focus ring: focusFill inside, a 5 px ring (2 out, 3 in) pulsing between
// focus2 and focus1, a soft shadow below. Draw it BEFORE the row's content.
void drawFocus(SDL_Renderer* renderer, const SDL_Rect& r, Uint32 now);
// The waiting spinner: 8 dots turning, centred on (cx, cy), 24 px across.
void drawSpinner(SDL_Renderer* renderer, int cx, int cy, Uint32 now);
// A check mark about 20 px wide, its box's top-left at (x, y).
void drawCheck(SDL_Renderer* renderer, int x, int y, SDL_Color c);

// A thin thumb (no track) showing where the view is in a longer content.
void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH,
                   int contentH, int scrollOffset);
// Text textures are cached per string and colour; this frees the ones not
// drawn for a few seconds. Call once per frame.
void trimTextCache();
// Drops every cached text texture (a theme change makes them all stale).
void clearTextCache();
void clearTextureCache();
SDL_Texture* getOrLoadImageTexture(SDL_Renderer* renderer, const std::string& path);
SDL_Texture* getOrLoadScreenshotThumbnail(SDL_Renderer* renderer, const AppScreenshot& entry);
// Downscaled (~thumbWidth px) texture for a file image — for grids showing many
// images (the gallery), so full-res textures don't pile up in memory. Never
// blocks: an image it has not seen before returns nullptr (draw a placeholder)
// and appears within a few frames, decoded off the render thread. Once made, a
// thumbnail is kept on the SD card, so later visits and later launches are a
// small read with no decode. MAIN THREAD ONLY.
SDL_Texture* getOrLoadThumbnailFromPath(SDL_Renderer* renderer, const std::string& path, int thumbWidth = 260);
// Build this image's thumbnail now, in the background, so the gallery never has
// to. Call it when an image is first saved: the user is coming out of a network
// wait, so the work is invisible — whereas fifty images all thumbnailed at once
// on a first gallery visit is not. No-op if the thumbnail already exists.
// MAIN THREAD ONLY.
void requestThumbnail(const std::string& path);

// The picture at `path` was deleted: forget its textures and delete its cached
// thumbnail file (raw pixels, larger than the picture itself). MAIN THREAD ONLY.
void forgetImage(const std::string& path);
// Cap how many CACHED thumbnails are read off the SD in one frame (call once per
// frame). Decoding is never counted — it does not happen on this thread.
void beginThumbnailFrame(int budget);
// Drive the thumbnail pipeline: call once per frame from the render thread. Does
// the file reads (sliced) and the texture uploads the worker cannot do itself.
void pumpThumbnailPipeline(SDL_Renderer* renderer);
// Stop the decoder thread and drop pending work. Call before clearTextureCache().
void shutdownThumbnailPipeline();
// On-screen size of an image fitted inside maxW x maxH (aspect preserved). A
// 16:9 guess until the texture is loaded, so the layout stays stable.
void fitImageSize(const std::string& path, int maxW, int maxH, int& outW, int& outH);
