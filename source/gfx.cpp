#include "gfx.h"
#include "theme.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

struct TextureKey {
    std::string text;
    SDL_Color color;
    TTF_Font* font;

    bool operator==(const TextureKey& o) const {
        return text == o.text &&
               color.r == o.color.r && color.g == o.color.g &&
               color.b == o.color.b && color.a == o.color.a &&
               font == o.font;
    }
};

namespace std {
    template <>
    struct hash<TextureKey> {
        size_t operator()(const TextureKey& k) const {
            size_t h1 = std::hash<std::string>{}(k.text);
            size_t h2 = ((size_t)k.color.r << 24) | ((size_t)k.color.g << 16) |
                        ((size_t)k.color.b << 8) | k.color.a;
            size_t h3 = std::hash<void*>{}(k.font);
            return h1 ^ (h2 << 1) ^ (h3 << 2);
        }
    };
}

struct TextureCacheEntry {
    SDL_Texture* texture;
    int w;
    int h;
};

static std::unordered_map<TextureKey, TextureCacheEntry> g_textureCache;

void clearTextureCache() {
    for (auto& pair : g_textureCache) {
        if (pair.second.texture) {
            SDL_DestroyTexture(pair.second.texture);
        }
    }
    g_textureCache.clear();
}

void drawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
              int x, int y, SDL_Color c) {
    if (text.empty()) return;

    TextureKey key{text, c, font};
    auto it = g_textureCache.find(key);
    SDL_Texture* texture = nullptr;
    int w = 0, h = 0;

    if (it != g_textureCache.end()) {
        texture = it->second.texture;
        w = it->second.w;
        h = it->second.h;
    } else {
        SDL_Surface* surface = TTF_RenderUTF8_Blended(font, text.c_str(), c);
        if (!surface) return;
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        w = surface->w;
        h = surface->h;
        SDL_FreeSurface(surface);
        if (texture) {
            g_textureCache[key] = {texture, w, h};
        } else {
            return;
        }
    }

    SDL_Rect dst{x, y, w, h};
    SDL_RenderCopy(renderer, texture, nullptr, &dst);
}

void drawTextEllipsized(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                        int x, int y, int maxWidth, SDL_Color c) {
    if (text.empty()) return;
    int w = 0;
    TTF_SizeUTF8(font, text.c_str(), &w, nullptr);
    if (w <= maxWidth) { drawText(renderer, font, text, x, y, c); return; }
    std::string s = text;
    while (!s.empty()) {
        s.pop_back();
        // Don't cut in the middle of a UTF-8 character.
        while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();
        std::string cand = s + "\xE2\x80\xA6";  // …
        int cw = 0;
        TTF_SizeUTF8(font, cand.c_str(), &cw, nullptr);
        if (cw <= maxWidth) { drawText(renderer, font, cand, x, y, c); return; }
    }
}

std::vector<std::string> wrapText(TTF_Font* font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    size_t paragraphStart = 0;
    while (paragraphStart <= text.size()) {
        size_t paragraphEnd = text.find('\n', paragraphStart);
        std::string paragraph = text.substr(paragraphStart,
            paragraphEnd == std::string::npos ? std::string::npos : paragraphEnd - paragraphStart);
        std::string line;
        size_t pos = 0;
        while (pos < paragraph.size()) {
            while (pos < paragraph.size() && paragraph[pos] == ' ') ++pos;
            size_t end = paragraph.find(' ', pos);
            std::string word = paragraph.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            std::string candidate = line.empty() ? word : line + " " + word;
            int width = 0;
            TTF_SizeUTF8(font, candidate.c_str(), &width, nullptr);
            if (!line.empty() && width > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        if (!line.empty()) lines.push_back(line);
        else if (paragraph.empty()) lines.push_back("");
        if (paragraphEnd == std::string::npos) break;
        paragraphStart = paragraphEnd + 1;
    }
    return lines;
}

void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(renderer, &rect);
}

// Anti-aliased quarter disc (coverage-based) for a filled corner.
static void aaFillCorner(SDL_Renderer* renderer, int bx, int by, int rad,
                         double cx, double cy, SDL_Color c) {
    for (int py = by; py < by + rad; ++py) {
        for (int px = bx; px < bx + rad; ++px) {
            double dx = px + 0.5 - cx, dy = py + 0.5 - cy;
            double dist = std::sqrt(dx * dx + dy * dy);
            double cov = 0.5 + (rad - dist);
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, (Uint8)(c.a * cov));
            SDL_RenderDrawPoint(renderer, px, py);
        }
    }
}

void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) { fillRect(renderer, x, y, w, h, c); return; }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);

    SDL_Rect rects[3] = {
        {x + r, y, w - 2 * r, h},
        {x, y + r, r, h - 2 * r},
        {x + w - r, y + r, r, h - 2 * r}
    };
    SDL_RenderFillRects(renderer, rects, 3);

    aaFillCorner(renderer, x,         y,         r, x + r,     y + r,     c);  // top-left
    aaFillCorner(renderer, x + w - r, y,         r, x + w - r, y + r,     c);  // top-right
    aaFillCorner(renderer, x,         y + h - r, r, x + r,     y + h - r, c);  // bottom-left
    aaFillCorner(renderer, x + w - r, y + h - r, r, x + w - r, y + h - r, c);  // bottom-right
}

// Anti-aliased quarter arc for a rounded outline.
static void aaStrokeCorner(SDL_Renderer* renderer, int bx, int by, int rad,
                           double cx, double cy, SDL_Color c) {
    for (int py = by; py < by + rad; ++py) {
        for (int px = bx; px < bx + rad; ++px) {
            double dx = px + 0.5 - cx, dy = py + 0.5 - cy;
            double dist = std::sqrt(dx * dx + dy * dy);
            double cov = 1.0 - std::fabs(dist - rad);
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, (Uint8)(c.a * cov));
            SDL_RenderDrawPoint(renderer, px, py);
        }
    }
}

void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) {
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
        SDL_Rect rect{x, y, w, h};
        SDL_RenderDrawRect(renderer, &rect);
        return;
    }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);

    SDL_RenderDrawLine(renderer, x + r, y,         x + w - r - 1, y);
    SDL_RenderDrawLine(renderer, x + r, y + h - 1, x + w - r - 1, y + h - 1);
    SDL_RenderDrawLine(renderer, x,         y + r, x,         y + h - r - 1);
    SDL_RenderDrawLine(renderer, x + w - 1, y + r, x + w - 1, y + h - r - 1);

    aaStrokeCorner(renderer, x,         y,         r, x + r,     y + r,     c);
    aaStrokeCorner(renderer, x + w - r, y,         r, x + w - r, y + r,     c);
    aaStrokeCorner(renderer, x,         y + h - r, r, x + r,     y + h - r, c);
    aaStrokeCorner(renderer, x + w - r, y + h - r, r, x + w - r, y + h - r, c);
}

void drawButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label,
                    int cx, int cy, SDL_Color bg) {
    int r = 13;
    fillRoundedRect(renderer, cx - r, cy - r, r * 2, r * 2, r, bg);
    int w = 0, h = 0;
    TTF_SizeUTF8(font, label.c_str(), &w, &h);
    drawText(renderer, font, label, cx - w / 2, cy - h / 2 - 1, Theme::textPrimary);
}

void drawShoulderButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label,
                            int cx, int cy, SDL_Color bg) {
    int w = 32, h = 18;
    fillRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, bg);
    drawRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, Theme::accentMuted);
    int tw = 0, th = 0;
    TTF_SizeUTF8(font, label.c_str(), &tw, &th);
    drawText(renderer, font, label, cx - tw / 2, cy - th / 2 - 1, Theme::textPrimary);
}

void drawSwitchActionButton(SDL_Renderer* renderer, TTF_Font* font, const std::string& btnText,
                            const std::string& labelText, int x, int y, int w, int h,
                            SDL_Color btnBg, bool focused) {
    fillRoundedRect(renderer, x, y, w, h, 8, focused ? Theme::bgHover : Theme::bgCard);
    drawRoundedRect(renderer, x, y, w, h, 8, focused ? Theme::accentCyan : Theme::accentMuted);

    int cy = y + h / 2;
    drawButtonIcon(renderer, font, btnText, x + 24, cy, btnBg);
    drawTextEllipsized(renderer, font, labelText, x + 48, cy - 9, w - 56, Theme::textPrimary);
}

bool languageNeedsUnicodeFont(const std::string& code) {
    return code == "ar" || code == "he" || code == "hi" || code == "vi" || code == "th" ||
           code == "zh-CN" || code == "zh-TW" || code == "ko";
}

int messageHeight(TTF_Font* font, const Message& message, int width) {
    return 44 + (int)wrapText(font, message.text, width - 36).size() * 27;
}

void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH,
                   int contentH, int scrollOffset) {
    if (contentH <= viewH) return;
    int trackH = viewH - 20;
    int thumbH = std::max(30, trackH * viewH / contentH);
    int maxScroll = contentH - viewH;
    int thumbY = 10 + (scrollOffset * (trackH - thumbH)) / std::max(1, maxScroll);

    fillRoundedRect(renderer, x, viewY + 10, Theme::scrollW, trackH, Theme::scrollW / 2, Theme::scrollTrack);
    fillRoundedRect(renderer, x, viewY + thumbY, Theme::scrollW, thumbH, Theme::scrollW / 2, Theme::scrollThumb);
}
