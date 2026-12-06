#include "ui.h"
#include "catalog.h"
#include "constants.h"
#include "gfx.h"
#include "i18n.h"
#include "theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <unordered_map>
#include <vector>

// ============================================================================
//  RENDERING — every screen, in the console's own visual language: flat rows,
//  one pulsing focus ring, button hints in the footer, two themes.
//
//  Drawing also records what is tappable (g_hits), so touch input acts on
//  exactly what is on screen.
// ============================================================================

using namespace Layout;

static std::vector<HitRegion> g_hits;

static void addHit(const SDL_Rect& r, Hit kind, int index = 0) {
    g_hits.push_back({r, kind, index});
}

HitRegion uiHitTest(int x, int y) {
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        const SDL_Rect& r = it->rect;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return *it;
    }
    return HitRegion{SDL_Rect{0, 0, 0, 0}, Hit::None, 0};
}

// ---- Small helpers ---------------------------------------------------------

static bool uiRTL(const Config& cfg) { return cfg.language == "he" || cfg.language == "ar"; }

static int fontH(const FontChain& f) { return f.primary() ? TTF_FontHeight(f.primary()) : 22; }

static int textW(const FontChain& f, const std::string& s) {
    int w = 0;
    measureText(f, s, &w, nullptr);
    return w;
}

static SDL_Color withAlpha(SDL_Color c, Uint8 a) { c.a = (Uint8)((int)c.a * a / 255); return c; }

// `text` shortened with an ellipsis to fit maxW.
static std::string ellipsize(const FontChain& f, const std::string& text, int maxW) {
    if (textW(f, text) <= maxW) return text;
    std::string s = text;
    while (!s.empty()) {
        s.pop_back();
        while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();
        std::string cand = s + "\xE2\x80\xA6";
        if (textW(f, cand) <= maxW) return cand;
    }
    return std::string();
}

// One line in the [x, x+w] box, vertically centred on midY, ellipsized; at the
// right edge when `right` (RTL labels, values).
static void drawLine(SDL_Renderer* r, const FontChain& f, const std::string& text, int x, int w,
                     int midY, SDL_Color c, bool right, Uint8 alpha = 255) {
    std::string s = ellipsize(f, text, w);
    if (s.empty()) return;
    int y = midY - fontH(f) / 2;
    int tx = right ? x + w - textW(f, s) : x;
    drawText(r, f, s, tx, y, c, alpha);
}

static void drawCentered(SDL_Renderer* r, const FontChain& f, const std::string& text, int cx,
                         int midY, SDL_Color c, Uint8 alpha = 255) {
    int w = textW(f, text);
    drawText(r, f, text, cx - w / 2, midY - fontH(f) / 2, c, alpha);
}

// Wrapping every message every frame is the costliest thing the UI does; the
// result only depends on the text, the font and the width.
// Returned by value: the cache can be cleared by the next call.
static std::vector<std::string> wrapCached(const FontChain& f, const std::string& text, int width) {
    static std::unordered_map<std::string, std::vector<std::string>> cache;
    if (cache.size() > 600) cache.clear();
    char head[48];
    snprintf(head, sizeof(head), "%p|%d|", (void*)f.primary(), width);
    std::string key = std::string(head) + text;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    return cache.emplace(key, wrapText(f, text, width)).first->second;
}

static SDL_Rect fitRect(int srcW, int srcH, int dstX, int dstY, int dstW, int dstH) {
    if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) return SDL_Rect{dstX, dstY, 0, 0};
    float scale = std::min((float)dstW / (float)srcW, (float)dstH / (float)srcH);
    int w = std::max(1, (int)(srcW * scale));
    int h = std::max(1, (int)(srcH * scale));
    return SDL_Rect{dstX + (dstW - w) / 2, dstY + (dstH - h) / 2, w, h};
}

int uiPaneX(const AppState& state) { return state.sidebarVisible ? paneXSidebar : paneXAlone; }
int uiChatViewHeight() { return chatBottom - chatTop; }

// The model's display name: Auto, or its catalog name (its ID if unknown).
static std::string modelDisplayName(const AppState& state) {
    if (state.config.model == MODEL_AUTO) return uiText(state.config, "model_auto");
    for (const ModelInfo& m : state.catalog.models)
        if (m.id == state.config.model) return m.name;
    return state.config.model;
}

static std::string languageName(const Config& cfg) {
    for (const auto& l : LANGUAGES) if (cfg.language == l.code) return l.name;
    return cfg.language;
}

static const char* themeKey(const std::string& theme) {
    if (theme == "light") return "theme_light";
    if (theme == "dark")  return "theme_dark";
    return "theme_system";
}

// ---- Frame: header and footer ----------------------------------------------

static void drawHeader(SDL_Renderer* r, const Fonts& fonts, const AppState& state,
                       const std::string& title, const std::string& subtitle = std::string()) {
    bool rtl = uiRTL(state.config);
    int subW = subtitle.empty() ? 0 : std::min(textW(fonts.body, subtitle), 420);
    int titleW = marginR - marginL - (subW ? subW + 40 : 0);
    int mid = headerH / 2;
    if (rtl) {
        drawLine(r, fonts.title, title, marginR - titleW, titleW, mid, P->text, true);
        if (subW) drawLine(r, fonts.body, subtitle, marginL, subW, mid, P->textSecondary, false);
    } else {
        drawLine(r, fonts.title, title, marginL, titleW, mid, P->text, false);
        if (subW) drawLine(r, fonts.body, subtitle, marginR - subW, subW, mid, P->textSecondary, true);
    }
    fillRect(r, ruleL, headerH - 1, ruleR - ruleL, 1, P->rule);
}

struct HintItem {
    Btn         btn;
    const char* label;
    u64         mask;            // the button this hint stands for, when tapped
    bool        pairZ = false;   // draw ZL and ZR together (zoom)
};

// Button hints, right-aligned to x=1220 (left-aligned and reversed in RTL),
// each one tappable. `light` draws them white (over a dark backdrop).
static void drawHints(SDL_Renderer* r, const Fonts& fonts, const AppState& state,
                      const std::vector<HintItem>& hints, bool light = false) {
    const FontChain& f = fonts.body;
    SDL_Color c = light ? SDL_Color{255, 255, 255, 255} : P->text;
    bool rtl = uiRTL(state.config);
    struct Placed { int w; const HintItem* h; };
    std::vector<Placed> items;
    for (const HintItem& h : hints) {
        int gw = h.pairZ ? buttonGlyphWidth(f, Btn::ZL) + 4 + buttonGlyphWidth(f, Btn::ZR)
                         : buttonGlyphWidth(f, h.btn);
        items.push_back({gw + 10 + textW(f, h.label), &h});
    }
    int top = footerMid - fontH(f) / 2;
    auto drawItem = [&](int x, const Placed& p) {
        const HintItem& h = *p.h;
        int gx = x;
        if (h.pairZ) {
            drawButtonGlyph(r, f, Btn::ZL, gx, top, c);
            gx += buttonGlyphWidth(f, Btn::ZL) + 4;
            drawButtonGlyph(r, f, Btn::ZR, gx, top, c);
            gx += buttonGlyphWidth(f, Btn::ZR);
        } else {
            drawButtonGlyph(r, f, h.btn, gx, top, c);
            gx += buttonGlyphWidth(f, h.btn);
        }
        drawText(r, f, h.label, gx + 10, top, c);
        addHit(SDL_Rect{x - 10, footerY, p.w + 20, screenH - footerY}, Hit::Button, (int)h.mask);
    };
    if (rtl) {
        int x = screenW - marginR;
        for (auto it = items.rbegin(); it != items.rend(); ++it) { drawItem(x, *it); x += it->w + 30; }
    } else {
        int x = marginR;
        for (auto it = items.rbegin(); it != items.rend(); ++it) { x -= it->w; drawItem(x, *it); x -= 30; }
    }
}

static void drawFooter(SDL_Renderer* r, const Fonts& fonts, const AppState& state,
                       const std::vector<HintItem>& hints, const std::string& status = std::string()) {
    fillRect(r, ruleL, footerY, ruleR - ruleL, 1, P->rule);
    if (!status.empty()) {
        bool rtl = uiRTL(state.config);
        drawLine(r, fonts.small, status, rtl ? 700 : marginL, 505, footerMid, P->textSecondary, rtl);
    }
    drawHints(r, fonts, state, hints);
}

// ---- Toast -------------------------------------------------------------------

void showToast(AppState& state, const std::string& text) {
    if (text.empty()) return;
    state.toastText  = text;
    state.toastBorn  = SDL_GetTicks();
    state.toastUntil = state.toastBorn + 4000;
}

static void drawToast(SDL_Renderer* r, const Fonts& fonts, AppState& state) {
    if (state.toastText.empty() || state.toastUntil == 0) return;
    Uint32 now = SDL_GetTicks();
    if (now >= state.toastUntil) { state.toastText.clear(); state.toastUntil = 0; return; }
    float a = 1.0f;
    Uint32 age = now - state.toastBorn, left = state.toastUntil - now;
    if (age < 150)  a = age / 150.0f;
    if (left < 300) a = std::min(a, left / 300.0f);
    const int w = 300, pad = 15;
    std::vector<std::string> lines = wrapCached(fonts.small, state.toastText, w - 2 * pad);
    int h = pad * 2 + (int)lines.size() * 22;
    // Top corner on the side away from the header title (mirrored in RTL).
    bool rtl = uiRTL(state.config);
    int slide = (int)((1.0f - a) * 40.0f);
    int x = rtl ? 15 - slide : screenW - w - 15 + slide;
    int y = 15;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    fillRoundedRect(r, x, y, w, h, radius, SDL_Color{0, 0, 0, (Uint8)(190 * a)});
    int ty = y + pad;
    for (const std::string& ln : lines) {
        int tx = rtl ? x + w - pad - textW(fonts.small, ln) : x + pad;
        drawText(r, fonts.small, ln, tx, ty, SDL_Color{255, 255, 255, 255}, (Uint8)(255 * a));
        ty += 22;
    }
}

// ---- Sidebar -------------------------------------------------------------------

static int convFirst(const AppState& s) {
    int total = (int)s.conversations.size();
    return std::max(0, std::min(s.sidebarFirstIndex, total - sideVisible));
}

static bool currentIsSaved(const AppState& state) {
    for (const Conversation& c : state.conversations)
        if (c.id == state.conversationId) return true;
    return false;
}

static void drawSidebar(SDL_Renderer* r, const Fonts& fonts, const AppState& state, Uint32 now) {
    fillRect(r, 0, headerH, sideW, footerY - headerH, P->sidebar);
    bool rtl = uiRTL(state.config);
    bool focusHere = state.screen == Screen::Chat && state.sidebarActive;

    // "New conversation": current while the chat on screen is not saved yet.
    SDL_Rect nr{sideRowX, sideNewY, sideRowW, rowH};
    if (focusHere && state.sidebarOnNew) drawFocus(r, nr, now);
    bool newCurrent = !currentIsSaved(state);
    if (newCurrent) fillRect(r, rtl ? sideRowX + sideRowW - 14 : sideRowX + 10, nr.y + 12, 4, rowH - 24, P->accent);
    drawLine(r, fonts.body, uiText(state.config, "new_conversation"), sideTextX, sideRowW - 50,
             nr.y + rowH / 2, newCurrent ? P->accent : P->text, rtl);
    addHit(nr, Hit::SidebarNew);

    fillRect(r, sideRowX, sideSepY, sideRowW, 1, P->separator);

    if (state.conversations.empty()) {
        drawLine(r, fonts.small, uiText(state.config, "none_saved"), sideTextX, sideRowW - 50,
                 sideListY + rowH / 2, P->textSecondary, rtl);
        return;
    }
    int first = convFirst(state);
    int n = (int)state.conversations.size();
    for (int i = first; i < n && i < first + sideVisible; ++i) {
        const Conversation& c = state.conversations[i];
        SDL_Rect row{sideRowX, sideListY + (i - first) * rowH, sideRowW, rowH};
        bool focused = focusHere && !state.sidebarOnNew && state.conversationSelection == i;
        bool active  = c.id == state.conversationId;
        if (focused) drawFocus(r, row, now);
        if (active) fillRect(r, rtl ? row.x + row.w - 14 : row.x + 10, row.y + 12, 4, rowH - 24, P->accent);
        drawLine(r, fonts.body, c.title, sideTextX, sideRowW - 50, row.y + rowH / 2,
                 active ? P->accent : P->text, rtl);
        addHit(row, Hit::SidebarConv, i);
    }
    drawScrollbar(r, sideW - 14, sideListY, sideVisible * rowH, n * rowH, first * rowH);
}

// ---- Chat --------------------------------------------------------------------

// Minutes since 1970 for a "YYYY-MM-DD HH:MM" stamp (0 if it is not one).
static long long stampMinutes(const std::string& ts, int* day = nullptr) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (std::sscanf(ts.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5) return 0;
    // Days from the civil date (Howard Hinnant's algorithm), no time zone involved.
    y -= mo <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = era * 146097 + doe - 719468;
    if (day) *day = (int)days;
    return days * 1440 + h * 60 + mi;
}

struct ChatItem {
    enum Kind { Separator, Text, Bubble, Image, Retry, Typing } kind;
    int msg = -1;                    // message index (-1 for separators, the typing line)
    int top = 0, height = 0;         // in content coordinates
    int x = 0, w = 0;                // horizontal placement (screen)
    std::vector<std::string> lines;  // Text, Bubble, Separator
    bool rtl = false;
    bool error = false;
    std::string path;                // Image
};

struct ChatLayout {
    std::vector<ChatItem> items;
    int height = 0;
};

static const int LINE = 32;          // body line step
static const int PARA = 16;          // an empty line (paragraph break)

static int linesHeight(const std::vector<std::string>& lines) {
    int h = 0;
    for (const std::string& l : lines) h += l.empty() ? PARA : LINE;
    return h;
}

// Image spans of the last frame's layout, for revealing a selected image.
static std::vector<std::pair<int, int>> g_imageSpans;   // per message: {top, height}, height 0 = none

static ChatLayout layoutChat(const Fonts& fonts, const AppState& state, int paneX) {
    ChatLayout L;
    int y = 10;                        // top padding inside the view
    int prevSpeaker = 0;               // 0 none, 1 user, 2 assistant/error
    long long prevMin = 0;
    int prevDay = -1;
    const std::vector<Message>& msgs = state.messages;
    g_imageSpans.assign(msgs.size(), {0, 0});

    for (int i = 0; i < (int)msgs.size(); ++i) {
        const Message& m = msgs[i];
        bool user = m.role == "user";
        int speaker = user ? 1 : 2;

        // A time line at the top and after a long pause or a new day.
        int day = -1;
        long long mins = stampMinutes(m.timestamp, &day);
        if (mins > 0 && (prevSpeaker == 0 || day != prevDay || mins - prevMin >= 30)) {
            if (prevSpeaker != 0) y += 20;
            ChatItem sep{ChatItem::Separator};
            sep.lines = {formatTimestamp(state.config, m.timestamp)};
            sep.top = y; sep.height = 22;
            L.items.push_back(sep);
            y += 22 + 20;
            prevSpeaker = 0;
        }
        if (mins > 0) { prevMin = mins; prevDay = day; }
        if (prevSpeaker != 0) y += (prevSpeaker == speaker) ? 10 : 30;
        prevSpeaker = speaker;

        int msgTop = y;
        if (!m.imagePath.empty()) {
            int iw = 0, ih = 0;
            if (user) fitImageSize(m.imagePath, 360, 203, iw, ih);
            else      fitImageSize(m.imagePath, 480, 270, iw, ih);
            ChatItem img{ChatItem::Image};
            img.msg = i; img.path = m.imagePath;
            img.top = y; img.height = ih; img.w = iw;
            img.x = user ? paneX + paneW - iw : paneX;
            L.items.push_back(img);
            g_imageSpans[i] = {y, ih};
            y += ih;
            if (!m.text.empty()) y += 10;
        }
        if (!m.text.empty()) {
            bool rtl = textIsRTL(m.text);
            if (user) {
                const std::vector<std::string>& lines = wrapCached(fonts.body, m.text, bubbleMaxW - 40);
                int maxW = 0;
                for (const std::string& l : lines) maxW = std::max(maxW, textW(fonts.body, l));
                ChatItem b{ChatItem::Bubble};
                b.msg = i; b.lines = lines; b.rtl = rtl;
                b.w = maxW + 40; b.x = paneX + paneW - b.w;
                b.top = y; b.height = linesHeight(lines) + 16;
                L.items.push_back(b);
                y += b.height;
            } else {
                const std::vector<std::string>& lines = wrapCached(fonts.body, m.text, paneW);
                ChatItem t{ChatItem::Text};
                t.msg = i; t.lines = lines; t.rtl = rtl; t.error = m.role == "error";
                t.x = paneX; t.w = paneW;
                t.top = y; t.height = linesHeight(lines);
                L.items.push_back(t);
                y += t.height;
            }
        }
        (void)msgTop;
    }

    bool typing = state.busy.load()
               && (state.pendingConvId.empty() || state.pendingConvId == state.conversationId);
    if (!msgs.empty() && msgs.back().role == "error" && !state.busy.load()
        && !state.recording && !state.sttBusy.load()) {
        ChatItem rt{ChatItem::Retry};
        rt.msg = (int)msgs.size() - 1;
        rt.top = y + 10; rt.height = LINE; rt.x = paneX;
        L.items.push_back(rt);
        y += 10 + LINE;
    }
    if (typing) {
        y += (prevSpeaker == 2) ? 10 : 30;
        ChatItem t{ChatItem::Typing};
        t.top = y; t.height = LINE; t.x = paneX;
        L.items.push_back(t);
        y += LINE;
    }
    L.height = y + 10;
    return L;
}

bool uiChatImageSpan(const AppState&, int messageIndex, int& top, int& height) {
    if (messageIndex < 0 || messageIndex >= (int)g_imageSpans.size()) return false;
    if (g_imageSpans[messageIndex].second <= 0) return false;
    top = g_imageSpans[messageIndex].first;
    height = g_imageSpans[messageIndex].second;
    return true;
}

static float fadeIn(Uint32 born, Uint32 now) {
    if (born == 0 || now - born >= 120) return 1.0f;
    return (float)(now - born) / 120.0f;
}

static void drawChatPane(SDL_Renderer* r, const Fonts& fonts, AppState& state, Uint32 now) {
    const int paneX = uiPaneX(state);
    const int viewH = uiChatViewHeight();
    bool paneFocus = state.screen == Screen::Chat && !state.sidebarActive;
    bool rtl = uiRTL(state.config);

    if (state.messages.empty() && !state.busy.load()) {
        int mid = chatTop + viewH / 2;
        drawCentered(r, fonts.title, uiText(state.config, "welcome"), paneX + paneW / 2, mid - 20, P->text);
        drawCentered(r, fonts.small, uiText(state.config, "ai_warning"), paneX + paneW / 2, mid + 22, P->textSecondary);
        state.chatMaxScroll = 0;
        state.scrollOffset = 0;
    } else {
        ChatLayout L = layoutChat(fonts, state, paneX);
        int maxScroll = std::max(0, L.height - viewH);
        state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));
        state.chatMaxScroll = maxScroll;
        int base = chatTop - state.scrollOffset;

        SDL_Rect clip{0, headerH, screenW, chatBottom + 5 - headerH};
        SDL_RenderSetClipRect(r, &clip);
        for (const ChatItem& it : L.items) {
            int top = base + it.top;
            if (top + it.height < headerH || top > chatBottom + 5) continue;
            Uint8 a = 255;
            if (it.msg >= 0 && it.msg < (int)state.messages.size())
                a = (Uint8)(255 * fadeIn(state.messages[it.msg].born, now));
            switch (it.kind) {
            case ChatItem::Separator:
                drawCentered(r, fonts.small, it.lines[0], paneX + paneW / 2, top + it.height / 2, P->textSecondary);
                break;
            case ChatItem::Text: {
                int y = top;
                SDL_Color c = it.error ? P->error : P->text;
                for (const std::string& l : it.lines) {
                    if (!l.empty()) drawTextAligned(r, fonts.body, l, it.x, it.x + it.w, y, c, it.rtl, a);
                    y += l.empty() ? PARA : LINE;
                }
                break;
            }
            case ChatItem::Bubble: {
                SDL_Color fill = withAlpha(P->userBubble, a);
                fillRoundedRect(r, it.x, top, it.w, it.height, radius, fill);
                if (P->fieldBorder.a) drawRoundedRect(r, it.x, top, it.w, it.height, radius, withAlpha(P->fieldBorder, a));
                int y = top + 8;
                for (const std::string& l : it.lines) {
                    if (!l.empty()) drawTextAligned(r, fonts.body, l, it.x + 20, it.x + it.w - 20, y, P->text, it.rtl, a);
                    y += l.empty() ? PARA : LINE;
                }
                break;
            }
            case ChatItem::Image: {
                SDL_Rect dst{it.x, top, it.w, it.height};
                bool focused = paneFocus && state.selectedImageMessage == it.msg;
                if (focused) drawFocus(r, SDL_Rect{dst.x - 3, dst.y - 3, dst.w + 6, dst.h + 6}, now);
                SDL_Texture* tex = getOrLoadImageTexture(r, it.path);
                if (tex) {
                    SDL_SetTextureAlphaMod(tex, a);
                    SDL_RenderCopy(r, tex, nullptr, &dst);
                    SDL_SetTextureAlphaMod(tex, 255);
                } else {
                    fillRect(r, dst.x, dst.y, dst.w, dst.h, P->userBubble);
                }
                // Only the visible part is tappable.
                SDL_Rect vis = dst;
                int y0 = std::max(vis.y, chatTop - 10), y1 = std::min(vis.y + vis.h, chatBottom);
                if (y1 > y0) { vis.y = y0; vis.h = y1 - y0; addHit(vis, Hit::ChatImage, it.msg); }
                break;
            }
            case ChatItem::Retry: {
                const char* label = uiText(state.config, "retry");
                int gw = buttonGlyphWidth(fonts.body, Btn::Y), lw = textW(fonts.body, label);
                int total = gw + 10 + lw;
                int x0 = rtl ? it.x + paneW - total : it.x;   // glyph first in reading order
                int gx = rtl ? x0 + lw + 10 : x0, lx = rtl ? x0 : x0 + gw + 10;
                drawButtonGlyph(r, fonts.body, Btn::Y, gx, top, P->text);
                drawText(r, fonts.body, label, lx, top, P->text);
                addHit(SDL_Rect{x0 - 10, top - 5, total + 20, LINE + 10}, Hit::ChatRetry);
                break;
            }
            case ChatItem::Typing: {
                float k = fadeIn(state.typingBorn, now);
                const char* label = uiText(state.config, "ai_thinking");
                int cx = rtl ? it.x + paneW - 12 : it.x + 12;
                int lx = rtl ? it.x + paneW - 36 - textW(fonts.body, label) : it.x + 36;
                drawSpinner(r, cx, top + LINE / 2, now);
                drawText(r, fonts.body, label, lx, top + (LINE - fontH(fonts.body)) / 2,
                         P->textSecondary, (Uint8)(255 * k));
                break;
            }
            }
        }
        SDL_RenderSetClipRect(r, nullptr);
        drawScrollbar(r, paneX + paneW + 20, chatTop, viewH, L.height, state.scrollOffset);
    }

    // Compose field.
    SDL_Rect field{paneX, composeY, paneW, composeH};
    bool fieldFocus = paneFocus && state.selectedImageMessage < 0;
    if (fieldFocus) drawFocus(r, field, now);
    else {
        fillRoundedRect(r, field.x, field.y, field.w, field.h, radius, P->field);
        if (P->fieldBorder.a) drawRoundedRect(r, field.x, field.y, field.w, field.h, radius, P->fieldBorder);
    }
    int mid = composeY + composeH / 2;
    if (state.recording) {
        Uint32 maxMs = (Uint32)MIC_MAX_SECONDS * 1000;
        Uint32 el = std::min(now - state.recordingStart, maxMs);
        fillRoundedRect(r, field.x + 20, mid - 5, 10, 10, 5, SDL_Color{0xFA, 0x5A, 0x3A, 255});
        char t[48];
        snprintf(t, sizeof(t), "%u:%02u / 0:%02d", el / 60000, (el / 1000) % 60, MIC_MAX_SECONDS);
        std::string line = std::string(uiText(state.config, "mic_recording")) + "   " + t;
        drawLine(r, fonts.body, line, field.x + 45, field.w - 65, mid, P->text, false);
        int barW = field.w - 10;
        fillRect(r, field.x + 5, field.y + field.h - 8, barW, 4, P->progressTrack);
        fillRect(r, field.x + 5, field.y + field.h - 8, (int)((long long)barW * el / maxMs), 4, P->accent);
    } else if (state.sttBusy.load()) {
        drawSpinner(r, field.x + 32, mid, now);
        drawLine(r, fonts.body, uiText(state.config, "mic_transcribing"), field.x + 56, field.w - 76, mid, P->textSecondary, false);
    } else {
        drawLine(r, fonts.body, uiText(state.config, "compose_hint"), field.x + 20, field.w - 40, mid, P->textSecondary, rtl);
    }
    addHit(field, Hit::Compose);
}

// The conversation the menu or the delete dialog is about (by id: the list may
// have been reordered under it by an answer arriving).
static std::string menuConversationTitle(const AppState& state) {
    for (const Conversation& conv : state.conversations)
        if (conv.id == state.menuConvId) return conv.title;
    return {};
}

static bool lastIsError(const AppState& state) {
    return !state.messages.empty() && state.messages.back().role == "error";
}

static std::vector<HintItem> chatHints(const AppState& state) {
    const Config& c = state.config;
    std::vector<HintItem> h;
    if (state.sidebarActive) {
        if (!state.sidebarOnNew && !state.conversations.empty())
            h.push_back({Btn::Y, uiText(c, "edit"), HidNpadButton_Y});
        h.push_back({Btn::B, uiText(c, "back"), HidNpadButton_B});
        h.push_back({Btn::A, uiText(c, "choose"), HidNpadButton_A});
        return h;
    }
    if (state.recording) {   // release R to send
        h.push_back({Btn::B, uiText(c, "no_cancel"), HidNpadButton_B});
        return h;
    }
    if (state.selectedImageMessage >= 0) {
        h.push_back({Btn::B, uiText(c, "back"), HidNpadButton_B});
        h.push_back({Btn::A, uiText(c, "view_capture"), HidNpadButton_A});
        return h;
    }
    bool idle = !state.busy.load() && !state.sttBusy.load();
    h.push_back({Btn::Plus, uiText(c, "options"), HidNpadButton_Plus});
    if (!state.busy.load()) h.push_back({Btn::X, uiText(c, "new"), HidNpadButton_X});
    if (idle) {
        h.push_back({Btn::L, uiText(c, "screenshot_short"), HidNpadButton_L});
        // Held, not tapped: a tap would be a press and release in one frame.
        if (state.micAvailable) h.push_back({Btn::R, uiText(c, "mic_short"), 0});
        if (lastIsError(state)) h.push_back({Btn::Y, uiText(c, "retry"), HidNpadButton_Y});
        h.push_back({Btn::A, uiText(c, "write"), HidNpadButton_A});
    }
    return h;
}

static void drawChatScreen(SDL_Renderer* r, const Fonts& fonts, AppState& state, Uint32 now) {
    std::string title = state.conversationTitle.empty()
        ? std::string(uiText(state.config, "new_conversation")) : state.conversationTitle;
    std::string sub = state.config.model == MODEL_AUTO ? std::string() : modelDisplayName(state);
    drawHeader(r, fonts, state, title, sub);
    if (state.sidebarVisible) drawSidebar(r, fonts, state, now);
    drawChatPane(r, fonts, state, now);
    drawFooter(r, fonts, state, chatHints(state));
}

// ---- Options -------------------------------------------------------------------

static void drawOptions(SDL_Renderer* r, const Fonts& fonts, const AppState& state, Uint32 now, bool focus) {
    const Config& c = state.config;
    drawHeader(r, fonts, state, uiText(c, "options"));
    struct Row { const char* label; std::string value; };
    Row rows[optCount] = {
        {uiText(c, "model"),    modelDisplayName(state)},
        {uiText(c, "language"), languageName(c)},
        {uiText(c, "theme"),    uiText(c, themeKey(c.theme))},
        {uiText(c, "about"),    APP_VERSION_STR},
        {uiText(c, "gallery"),  ""},
        {uiText(c, "quit"),     ""},
    };
    bool rtl = uiRTL(c);
    for (int i = 0; i < optCount; ++i) {
        SDL_Rect row{optX, optY + i * rowH, optW, rowH};
        if (focus && state.menuSelection == i) drawFocus(r, row, now);
        else if (i < optCount - 1) fillRect(r, optX, row.y + rowH - 1, optW, 1, P->separator);
        int mid = row.y + rowH / 2;
        int valW = rows[i].value.empty() ? 0 : std::min(textW(fonts.body, rows[i].value), 520);
        int labelW = optW - 60 - (valW ? valW + 40 : 0);
        if (rtl) {
            drawLine(r, fonts.body, rows[i].label, row.x + row.w - 30 - labelW, labelW, mid, P->text, true);
            if (valW) drawLine(r, fonts.body, rows[i].value, row.x + 30, valW, mid, P->value, false);
        } else {
            drawLine(r, fonts.body, rows[i].label, row.x + 30, labelW, mid, P->text, false);
            if (valW) drawLine(r, fonts.body, rows[i].value, row.x + row.w - 30 - valW, valW, mid, P->value, true);
        }
        addHit(row, Hit::Option, i);
    }
}

// ---- Pickers (model, language, conversation menu) -----------------------------

static const int PICK_ROWS_H = 480;   // the list part of a picker, at most

int uiPickerRowCount(const AppState& state) {
    switch (state.screen) {
        case Screen::Models:           return 1 + std::max(1, (int)state.pickerModels.size());
        case Screen::Languages:        return LANGUAGE_COUNT;
        case Screen::ConversationMenu: return 2;
        default:                       return 0;
    }
}

bool uiPickerRowSelectable(const AppState& state, int row) {
    if (row < 0 || row >= uiPickerRowCount(state)) return false;
    // The "list unavailable" line of an empty catalog is information only.
    return !(state.screen == Screen::Models && row == 1 && state.pickerModels.empty());
}

static int pickerRowHeight(const AppState& state, int row) {
    return (state.screen == Screen::Models && row == 0) ? pickAutoH : pickRowH;
}

// How many rows fit when the list starts at `first`.
static int rowsFitting(const AppState& state, int first) {
    int n = uiPickerRowCount(state), h = 0, k = 0;
    for (int i = first; i < n; ++i) {
        h += pickerRowHeight(state, i);
        if (h > PICK_ROWS_H) break;
        ++k;
    }
    return std::max(1, k);
}

int uiPickerVisibleRows(const AppState& state) { return rowsFitting(state, state.pickerFirst); }

int uiPickerMaxFirst(const AppState& state) {
    int n = uiPickerRowCount(state);
    for (int first = 0; first < n; ++first)
        if (first + rowsFitting(state, first) >= n) return first;
    return 0;
}

static int pickerListHeight(const AppState& state) {
    int n = uiPickerRowCount(state), h = 0;
    for (int i = 0; i < n; ++i) h += pickerRowHeight(state, i);
    return std::min(h, PICK_ROWS_H);
}

static SDL_Rect pickerPanel(const AppState& state) {
    int h = pickTitleH + 10 + pickerListHeight(state) + 10;
    return SDL_Rect{pickX, (screenH - h) / 2, pickW, h};
}

// The backdrop under pickers and dialogs: the footer stays undimmed, with the
// overlay's own hints.
static void drawBackdrop(SDL_Renderer* r, Uint8 alpha) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    fillRect(r, 0, 0, screenW, footerY, SDL_Color{0, 0, 0, alpha});
    fillRect(r, 0, footerY, screenW, screenH - footerY, P->bg);
    addHit(SDL_Rect{0, 0, screenW, footerY}, Hit::PickerOutside);
}

static void drawPicker(SDL_Renderer* r, const Fonts& fonts, const AppState& state, Uint32 now) {
    const Config& c = state.config;
    drawBackdrop(r, 178);
    SDL_Rect p = pickerPanel(state);
    fillRoundedRect(r, p.x, p.y, p.w, p.h, radius, P->dialog);
    addHit(p, Hit::None);
    bool rtl = uiRTL(c);

    std::string title;
    if (state.screen == Screen::Models)         title = uiText(c, "model");
    else if (state.screen == Screen::Languages) title = uiText(c, "language");
    else                                        title = menuConversationTitle(state);
    drawLine(r, fonts.title, title, p.x + 40, p.w - 80, p.y + pickTitleH / 2, P->text, rtl);
    fillRect(r, p.x + 20, p.y + pickTitleH, p.w - 40, 1, P->dialogSeparator);

    int listY = p.y + pickTitleH + 10;
    int listH = pickerListHeight(state);
    int n = uiPickerRowCount(state);
    int first = std::max(0, std::min(state.pickerFirst, n - 1));
    SDL_Rect clip{p.x, listY - 5, p.w, listH + 10};
    SDL_RenderSetClipRect(r, &clip);
    int y = listY;
    int contentH = 0, offset = 0;
    for (int i = 0; i < n; ++i) { if (i < first) offset += pickerRowHeight(state, i); contentH += pickerRowHeight(state, i); }
    for (int i = first; i < n; ++i) {
        int h = pickerRowHeight(state, i);
        if (y + h > listY + listH) break;
        SDL_Rect row{p.x + 10, y, p.w - 20, h};
        bool selectable = uiPickerRowSelectable(state, i);
        if (selectable && state.pickerSel == i) drawFocus(r, row, now);
        int textX = row.x + 30, textW_ = row.w - 110;
        bool checked = false;
        if (state.screen == Screen::Models) {
            if (i == 0) {
                checked = c.model == MODEL_AUTO;
                drawLine(r, fonts.body, uiText(c, "model_auto"), textX, textW_, row.y + 30, P->text, rtl);
                drawLine(r, fonts.small, uiText(c, "model_note"), textX, textW_, row.y + 62, P->textSecondary, rtl);
            } else if (state.pickerModels.empty()) {
                drawLine(r, fonts.small, uiText(c, "models_offline"), textX, row.w - 60, row.y + h / 2, P->valueFaint, rtl);
            } else {
                const ModelInfo& m = state.pickerModels[i - 1];
                checked = c.model == m.id;
                std::string badge = m.imageInput ? uiText(c, "vision_badge") : "";
                int bw = badge.empty() ? 0 : textW(fonts.small, badge) + 20;
                std::string name = ellipsize(fonts.body, m.name, textW_ - (bw ? bw + 10 : 0));
                int nw = textW(fonts.body, name);
                int nx = rtl ? textX + textW_ - nw : textX;
                drawText(r, fonts.body, name, nx, row.y + (h - fontH(fonts.body)) / 2, P->text);
                if (bw) {
                    int bx = rtl ? nx - 10 - bw : nx + nw + 10;
                    int by = row.y + (h - 26) / 2;
                    drawRoundedRect(r, bx, by, bw, 26, radius, P->textSecondary);
                    drawText(r, fonts.small, badge, bx + 10, by + (26 - fontH(fonts.small)) / 2, P->textSecondary);
                }
            }
        } else if (state.screen == Screen::Languages) {
            checked = c.language == LANGUAGES[i].code;
            drawLine(r, fonts.body, LANGUAGES[i].name, textX, textW_, row.y + h / 2, P->text, rtl);   // aligned with the UI
        } else {
            drawLine(r, fonts.body, uiText(c, i == 0 ? "rename" : "delete"), textX, textW_, row.y + h / 2, P->text, rtl);
        }
        if (checked) drawCheck(r, rtl ? row.x + 25 : row.x + row.w - 50, row.y + h / 2 - 11, P->value);
        if (selectable) addHit(row, Hit::PickerRow, i);
        y += h;
    }
    SDL_RenderSetClipRect(r, nullptr);
    drawScrollbar(r, p.x + p.w - 10, listY, listH, contentH, offset);
}

// ---- Dialog --------------------------------------------------------------------

static void drawDeleteDialog(SDL_Renderer* r, const Fonts& fonts, const AppState& state, Uint32 now) {
    const Config& c = state.config;
    drawBackdrop(r, 100);
    std::string title = menuConversationTitle(state);
    const int textW_ = dlgW - 2 * 115;
    std::vector<std::string> lines = wrapCached(fonts.body, uiText(c, "confirm_delete"), textW_);
    int textH = (int)lines.size() * LINE + (title.empty() ? 0 : 10 + 22);
    int h = 60 + textH + 60 + dlgBtnH;
    SDL_Rect d{(screenW - dlgW) / 2, (screenH - h) / 2, dlgW, h};
    fillRoundedRect(r, d.x, d.y, d.w, d.h, radius, P->dialog);
    addHit(d, Hit::None);
    int y = d.y + 60;
    for (const std::string& l : lines) { drawCentered(r, fonts.body, l, d.x + d.w / 2, y + LINE / 2, P->text); y += LINE; }
    if (!title.empty())
        drawCentered(r, fonts.small, ellipsize(fonts.small, title, textW_), d.x + d.w / 2, y + 10 + 11, P->textSecondary);
    int by = d.y + d.h - dlgBtnH;
    fillRect(r, d.x, by, d.w, 2, P->dialogSeparator);
    fillRect(r, d.x + d.w / 2 - 1, by, 2, dlgBtnH, P->dialogSeparator);
    const char* labels[2] = {uiText(c, "no_cancel"), uiText(c, "delete")};
    for (int i = 0; i < 2; ++i) {
        SDL_Rect b{d.x + i * (d.w / 2) + (i ? 1 : 0), by + 2, d.w / 2 - 1, dlgBtnH - 2};
        if (state.dialogSelection == i) drawFocus(r, SDL_Rect{b.x + 6, b.y + 6, b.w - 12, b.h - 12}, now);
        drawCentered(r, fonts.body, labels[i], b.x + b.w / 2, b.y + b.h / 2, P->dialogButton);
        addHit(b, Hit::DialogButton, i);
    }
}

// ---- Image grids ----------------------------------------------------------------

static SDL_Rect tileRect(int i, float scroll) {
    int col = i % gridCols, row = i / gridCols;
    return SDL_Rect{gridX + col * (tileW + gridGap), gridTop + row * gridStep - (int)(scroll + 0.5f), tileW, tileH};
}

template <typename ThumbFn>
static void drawGrid(SDL_Renderer* r, int total, int sel, const GridView& v, Uint32 now, bool focus, ThumbFn thumb) {
    SDL_Rect clip{0, gridViewY, screenW, gridViewH};
    SDL_RenderSetClipRect(r, &clip);
    for (int i = 0; i < total; ++i) {
        SDL_Rect t = tileRect(i, v.scroll);
        if (t.y + t.h < gridViewY - 10 || t.y > gridViewY + gridViewH + 10) continue;
        if (focus && i == sel) drawFocus(r, SDL_Rect{t.x - 3, t.y - 3, t.w + 6, t.h + 6}, now);
        fillRect(r, t.x, t.y, t.w, t.h, P->sidebar);
        if (SDL_Texture* tex = thumb(i)) {
            int iw = 0, ih = 0;
            SDL_QueryTexture(tex, nullptr, nullptr, &iw, &ih);
            SDL_Rect dst = fitRect(iw, ih, t.x, t.y, t.w, t.h);
            SDL_RenderCopy(r, tex, nullptr, &dst);
        }
        SDL_Rect vis = t;
        int y0 = std::max(vis.y, gridViewY), y1 = std::min(vis.y + vis.h, gridViewY + gridViewH);
        if (y1 > y0) { vis.y = y0; vis.h = y1 - y0; addHit(vis, Hit::Tile, i); }
    }
    SDL_RenderSetClipRect(r, nullptr);
    int rows = (total + gridCols - 1) / gridCols;
    drawScrollbar(r, screenW - 40, gridViewY, gridViewH, std::max(0, rows * gridStep - gridGap + 30), (int)v.scroll);
}

static std::string counterText(int sel, int total) {
    char b[32];
    snprintf(b, sizeof(b), "%d / %d", sel + 1, total);
    return b;
}

static void drawScreenshots(SDL_Renderer* r, const Fonts& fonts, AppState& state, Uint32 now) {
    const Config& c = state.config;
    drawHeader(r, fonts, state, uiText(c, "capture_title"));
    int total = (int)state.screenshotEntries.size();
    std::vector<HintItem> hints = {{Btn::B, uiText(c, "back"), HidNpadButton_B}};
    std::string status;
    if (total == 0) {
        drawLine(r, fonts.body, uiText(c, "no_capture"), marginL, marginR - marginL, gridTop + 30, P->textSecondary, uiRTL(c));
    } else {
        drawGrid(r, total, state.screenshotSelection, state.scrView, now, true,
                 [&](int i) { return getOrLoadScreenshotThumbnail(r, state.screenshotEntries[i]); });
        hints.push_back({Btn::Y, uiText(c, "preview"), HidNpadButton_Y});
        hints.push_back({Btn::A, uiText(c, "choose"), HidNpadButton_A});
        status = counterText(state.screenshotSelection, total);
    }
    drawFooter(r, fonts, state, hints, status);
}

static void drawGallery(SDL_Renderer* r, const Fonts& fonts, AppState& state, Uint32 now) {
    const Config& c = state.config;
    drawHeader(r, fonts, state, uiText(c, "gallery"));
    int total = (int)state.galleryImages.size();
    std::vector<HintItem> hints = {{Btn::B, uiText(c, "back"), HidNpadButton_B}};
    std::string status;
    if (total == 0) {
        int y = gridTop + 15;
        std::vector<std::string> emptyLines = wrapCached(fonts.body, uiText(c, "gallery_empty"), marginR - marginL);
        for (const std::string& l : emptyLines) {
            drawLine(r, fonts.body, l, marginL, marginR - marginL, y + LINE / 2, P->textSecondary, uiRTL(c));
            y += LINE;
        }
    } else {
        drawGrid(r, total, state.gallerySelection, state.galView, now, true,
                 [&](int i) { return getOrLoadThumbnailFromPath(r, state.galleryImages[i].path); });
        hints.push_back({Btn::Y, uiText(c, "preview"), HidNpadButton_Y});
        hints.push_back({Btn::A, uiText(c, "go_to_chat"), HidNpadButton_A});
        int sel = std::max(0, std::min(state.gallerySelection, total - 1));
        status = counterText(sel, total) + "  \xC2\xB7  "
               + uiText(c, state.galleryImages[sel].generated ? "gallery_generated" : "gallery_given");
    }
    drawFooter(r, fonts, state, hints, status);
}

// ---- Image viewer ---------------------------------------------------------------

static void drawViewer(SDL_Renderer* r, const Fonts& fonts, AppState& state, Uint32 now) {
    const Config& c = state.config;
    fillRect(r, 0, 0, screenW, screenH, SDL_Color{0, 0, 0, 255});
    if (SDL_Texture* tex = getOrLoadImageTexture(r, state.imageViewerPath)) {
        int iw = 0, ih = 0;
        SDL_QueryTexture(tex, nullptr, nullptr, &iw, &ih);
        SDL_Rect dst = fitRect(iw, ih, 0, 0, screenW, screenH);
        if (state.viewerZoom != 1.0f) {
            int cx = dst.x + dst.w / 2, cy = dst.y + dst.h / 2;
            dst.w = (int)(dst.w * state.viewerZoom);
            dst.h = (int)(dst.h * state.viewerZoom);
            dst.x = cx - dst.w / 2; dst.y = cy - dst.h / 2;
        }
        int maxPanX = std::max(0, (dst.w - screenW) / 2);
        int maxPanY = std::max(0, (dst.h - screenH) / 2);
        state.viewerPanX = std::max((float)-maxPanX, std::min(state.viewerPanX, (float)maxPanX));
        state.viewerPanY = std::max((float)-maxPanY, std::min(state.viewerPanY, (float)maxPanY));
        dst.x += (int)state.viewerPanX;
        dst.y += (int)state.viewerPanY;
        SDL_RenderCopy(r, tex, nullptr, &dst);
    }
    // The hints fade away after 3 s without input, leaving the picture alone.
    Uint32 idle = now - state.viewerActiveAt;
    if (idle > 3300) return;
    Uint8 a = idle < 3000 ? 255 : (Uint8)(255 * (3300 - idle) / 300);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    fillRect(r, 0, footerY, screenW, screenH - footerY, SDL_Color{0, 0, 0, (Uint8)(178 * a / 255)});
    if (a < 255) return;

    bool shot = state.imageViewerReturn == Screen::Screenshots;
    bool gal  = state.imageViewerReturn == Screen::Gallery;
    std::vector<HintItem> hints = {
        {Btn::ZL, uiText(c, "zoom"), 0, true},   // held, not tapped
        {Btn::B, uiText(c, "back"), HidNpadButton_B},
    };
    if (shot) hints.push_back({Btn::A, uiText(c, "choose"), HidNpadButton_A});
    if (gal)  hints.push_back({Btn::A, uiText(c, "go_to_chat"), HidNpadButton_A});
    drawHints(r, fonts, state, hints, true);

    int cur = 0, tot = 0;
    if (shot)     { cur = state.screenshotSelection + 1; tot = (int)state.screenshotEntries.size(); }
    else if (gal) { cur = state.gallerySelection + 1;    tot = (int)state.galleryImages.size(); }
    else {
        int seen = 0;
        for (int i = 0; i < (int)state.messages.size(); ++i)
            if (!state.messages[i].imagePath.empty()) { ++seen; ++tot; if (i == state.selectedImageMessage) cur = seen; }
    }
    if (tot > 1) {   // on the side the hints leave free (they start on the left in RTL)
        char b[32];
        snprintf(b, sizeof(b), "%d / %d", cur, tot);
        bool rtl = uiRTL(c);
        drawLine(r, fonts.small, b, rtl ? screenW - marginL - 300 : marginL, 300, footerMid,
                 SDL_Color{255, 255, 255, 255}, rtl);
    }
}

// ---- Notice (first launch, About) ------------------------------------------------

static void drawNotice(SDL_Renderer* r, const Fonts& fonts, const AppState& state, Uint32 now) {
    const Config& c = state.config;
    drawHeader(r, fonts, state, uiText(c, state.noticeFromAbout ? "about" : "notice_title"));
    bool rtl = uiRTL(c);
    int y = noticeY;
    std::vector<std::string> bodyLines = wrapCached(fonts.body, uiText(c, "notice_body"), noticeW);
    for (const std::string& l : bodyLines) {
        if (!l.empty()) drawTextAligned(r, fonts.body, l, noticeX, noticeX + noticeW, y, P->text, rtl);
        y += l.empty() ? PARA : LINE;
    }
    if (state.noticeFromAbout) {
        y += 20;
        drawTextAligned(r, fonts.small, "ChatNX " APP_VERSION_STR "  \xC2\xB7  github.com/Jonathan8520/ChatNX",
                        noticeX, noticeX + noticeW, y, P->textSecondary, false);
        y += 22;
    }
    SDL_Rect b{(screenW - 300) / 2, std::max(530, y + 40), 300, 60};
    drawFocus(r, b, now);
    drawCentered(r, fonts.body, uiText(c, "notice_ok"), b.x + b.w / 2, b.y + b.h / 2, P->text);
    addHit(b, Hit::NoticeButton);

    std::vector<HintItem> hints;
    if (state.noticeFromAbout) hints.push_back({Btn::B, uiText(c, "back"), HidNpadButton_B});
    else                       hints.push_back({Btn::Plus, uiText(c, "quit"), HidNpadButton_Plus});
    hints.push_back({Btn::A, uiText(c, "notice_ok"), HidNpadButton_A});
    drawFooter(r, fonts, state, hints);
}

// ---- Scroll areas (drag) --------------------------------------------------------

ScrollArea uiScrollAreaAt(const AppState& state, int x, int y) {
    switch (state.screen) {
    case Screen::Chat:
        if (state.sidebarVisible && x < sideW && y >= sideListY && y < sideListY + sideVisible * rowH) return ScrollArea::Sidebar;
        if (x >= uiPaneX(state) - 30 && y >= headerH && y < chatBottom) return ScrollArea::Chat;
        return ScrollArea::None;
    case Screen::Models: case Screen::Languages: case Screen::ConversationMenu: {
        SDL_Rect p = pickerPanel(state);
        if (x >= p.x && x < p.x + p.w && y >= p.y + pickTitleH && y < p.y + p.h) return ScrollArea::Picker;
        return ScrollArea::None;
    }
    case Screen::Screenshots: case Screen::Gallery:
        if (y >= gridViewY && y < gridViewY + gridViewH) return ScrollArea::Grid;
        return ScrollArea::None;
    default:
        return ScrollArea::None;
    }
}

// ---- Main rendering ---------------------------------------------------------------

void renderApp(SDL_Renderer* renderer, const Fonts& fonts, AppState& state) {
    Uint32 now = SDL_GetTicks();
    g_hits.clear();
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, P->bg.r, P->bg.g, P->bg.b, 255);
    SDL_RenderClear(renderer);
    beginThumbnailFrame(2);
    pumpThumbnailPipeline(renderer);
    trimTextCache();

    switch (state.screen) {
    case Screen::Notice:
        drawNotice(renderer, fonts, state, now);
        break;
    case Screen::Chat:
        drawChatScreen(renderer, fonts, state, now);
        break;
    case Screen::ConfirmDelete:
        drawChatScreen(renderer, fonts, state, now);
        g_hits.clear();   // nothing under the dialog is reachable
        drawDeleteDialog(renderer, fonts, state, now);
        fillRect(renderer, ruleL, footerY, ruleR - ruleL, 1, P->rule);
        drawHints(renderer, fonts, state, {{Btn::B, uiText(state.config, "back"), HidNpadButton_B},
                                           {Btn::A, uiText(state.config, "choose"), HidNpadButton_A}});
        break;
    case Screen::Options:
        drawOptions(renderer, fonts, state, now, true);
        drawFooter(renderer, fonts, state, {{Btn::B, uiText(state.config, "back"), HidNpadButton_B},
                                            {Btn::A, uiText(state.config, "choose"), HidNpadButton_A}});
        break;
    case Screen::Models: case Screen::Languages: case Screen::ConversationMenu:
        if (state.pickerReturn == Screen::Chat) drawChatScreen(renderer, fonts, state, now);
        else                                    drawOptions(renderer, fonts, state, now, false);
        g_hits.clear();
        drawPicker(renderer, fonts, state, now);
        fillRect(renderer, ruleL, footerY, ruleR - ruleL, 1, P->rule);
        drawHints(renderer, fonts, state, {{Btn::B, uiText(state.config, "back"), HidNpadButton_B},
                                           {Btn::A, uiText(state.config, "choose"), HidNpadButton_A}});
        break;
    case Screen::Screenshots:
        drawScreenshots(renderer, fonts, state, now);
        break;
    case Screen::Gallery:
        drawGallery(renderer, fonts, state, now);
        break;
    case Screen::ImageViewer:
        drawViewer(renderer, fonts, state, now);
        break;
    }
    drawToast(renderer, fonts, state);
    SDL_RenderPresent(renderer);
}
