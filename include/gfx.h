#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string>
#include <vector>
#include "types.h"

// ============================================================================
//  GRAPHICS PRIMITIVES — text, anti-aliased rounded rectangles, icons.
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

std::vector<std::string> wrapText(const FontChain& font, const std::string& text, int maxWidth);

// Fallback-aware pixel metrics (drop-in replacement for TTF_SizeUTF8).
// w and/or h may be null.
void measureText(const FontChain& font, const std::string& text, int* w, int* h);

void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c);
void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);
void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);

void drawButtonIcon(SDL_Renderer* renderer, const FontChain& font, const std::string& label,
                    int cx, int cy, SDL_Color bg);
void drawShoulderButtonIcon(SDL_Renderer* renderer, const FontChain& font, const std::string& label,
                            int cx, int cy, SDL_Color bg);
void drawSwitchActionButton(SDL_Renderer* renderer, const FontChain& font, const std::string& btnText,
                            const std::string& labelText, int x, int y, int w, int h,
                            SDL_Color btnBg, bool focused);

int  messageHeight(const FontChain& font, const Message& message, int width);
void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH,
                   int contentH, int scrollOffset);
void clearTextureCache();
SDL_Texture* getOrLoadImageTexture(SDL_Renderer* renderer, const std::string& path);
SDL_Texture* getOrLoadScreenshotThumbnail(SDL_Renderer* renderer, const AppScreenshot& entry);
// Downscaled (~thumbWidth px) texture for a file image — for grids showing many
// images (the gallery), so full-res textures don't pile up in memory.
SDL_Texture* getOrLoadThumbnailFromPath(SDL_Renderer* renderer, const std::string& path, int thumbWidth = 260);
// Cap how many NEW thumbnails getOrLoadThumbnailFromPath decodes this frame (call
// once per frame). Prevents a scroll hitch when many uncached thumbnails appear.
void beginThumbnailFrame(int budget);
// On-screen size of a chat-bubble image (aspect preserved within a max box).
void chatImageSize(const std::string& path, int& outW, int& outH);
extern SDL_Texture* g_dialogTexture;
