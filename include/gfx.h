#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string>
#include <vector>
#include "types.h"

// ============================================================================
//  GRAPHICS PRIMITIVES — text, anti-aliased rounded rectangles, icons.
// ============================================================================

void drawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
              int x, int y, SDL_Color c);

// Draws `text` truncated on the right with an ellipsis if it exceeds maxWidth (pixels).
void drawTextEllipsized(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                        int x, int y, int maxWidth, SDL_Color c);

std::vector<std::string> wrapText(TTF_Font* font, const std::string& text, int maxWidth);

void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c);
void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);
void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c);

void drawButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label,
                    int cx, int cy, SDL_Color bg);
void drawShoulderButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label,
                            int cx, int cy, SDL_Color bg);
void drawSwitchActionButton(SDL_Renderer* renderer, TTF_Font* font, const std::string& btnText,
                            const std::string& labelText, int x, int y, int w, int h,
                            SDL_Color btnBg, bool focused);

bool languageNeedsUnicodeFont(const std::string& code);
int  messageHeight(TTF_Font* font, const Message& message, int width);
void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH,
                   int contentH, int scrollOffset);
void clearTextureCache();
