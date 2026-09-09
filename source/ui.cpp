#include "ui.h"
#include "constants.h"
#include "gfx.h"
#include "i18n.h"
#include "net.h"
#include "theme.h"
#include "pairing_server.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// ---- Internal helpers ------------------------------------------------------

// Scroll window: returns the viewport starting index.
static int convFirst(const AppState& s) {
    int total = (int)s.conversations.size();
    return std::max(0, std::min(s.sidebarFirstIndex, total - Layout::convVisible));
}
static int langFirst(const AppState& s) {
    return std::max(0, std::min(s.languageFirstIndex, LANGUAGE_COUNT - Layout::langVisible));
}
// Left edge of the 3-column image grid within the main pane.
static int gridBaseX(int mainPaneX, int mainPaneW) {
    return mainPaneX + (mainPaneW - (3 * Layout::gridCardW + 2 * Layout::gridGapX)) / 2;
}

// Whether the UI should mirror horizontally: true only for the bundled RTL
// interface languages. Drives label/value/chevron sides on the settings screens.
static bool uiRTL(const Config& cfg) {
    return cfg.language == "he" || cfg.language == "ar";
}

// Largest rect of srcW:srcH aspect that fits inside the dst box, centred in it.
// Grid cells are uniform, so a non-16:9 image is letterboxed rather than squashed.
static SDL_Rect fitRect(int srcW, int srcH, int dstX, int dstY, int dstW, int dstH) {
    if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) return SDL_Rect{dstX, dstY, 0, 0};
    float scale = std::min((float)dstW / (float)srcW, (float)dstH / (float)srcH);
    int w = std::max(1, (int)(srcW * scale));
    int h = std::max(1, (int)(srcH * scale));
    return SDL_Rect{dstX + (dstW - w) / 2, dstY + (dstH - h) / 2, w, h};
}

// Smooth, clipped 3-column image grid. Scroll is eased in the input loop (see
// animateGrid); the selection highlight is the shared cross-pane hover drawn in
// renderApp. This only draws the cells; the caller supplies thumbnail and caption.
static void drawImageGrid(SDL_Renderer* r, const FontChain& small, int mainPaneX, int mainPaneW,
                          int total, const GridView& v,
                          const std::function<SDL_Texture*(int)>& thumb,
                          const std::function<void(int idx, int x, int y)>& caption) {
    using namespace Layout;
    int baseX = gridBaseX(mainPaneX, mainPaneW);
    int sc = (int)(v.scroll + 0.5f);
    SDL_Rect clip{ mainPaneX, gridTop, mainPaneW, gridViewH };
    SDL_RenderSetClipRect(r, &clip);
    for (int i = 0; i < total; ++i) {
        int x = baseX + (i % 3) * (gridCardW + gridGapX);
        int y = gridTop + (i / 3) * gridRowH - sc;
        if (y + gridCardH < gridTop || y > gridTop + gridViewH) continue;   // cull
        fillRoundedRect(r, x, y, gridCardW, gridCardH, 8, Theme::bgCard);
        drawRoundedRect(r, x, y, gridCardW, gridCardH, 8, Theme::accentMuted);
        // The thumb box is fixed, the images are not: always lay the dark frame
        // first, then fit the image inside it so it keeps its aspect ratio.
        fillRect(r, x + 10, y + 10, 240, 135, Theme::bgDeep);
        SDL_Texture* t = thumb(i);
        if (t) {
            int iw = 0, ih = 0;
            SDL_QueryTexture(t, nullptr, nullptr, &iw, &ih);
            SDL_Rect th = fitRect(iw, ih, x + 10, y + 10, 240, 135);
            SDL_RenderCopy(r, t, nullptr, &th);
        } else {
            int nw = 0, nh = 0; measureText(small, "N/A", &nw, &nh);
            drawText(r, small, "N/A", x + 10 + (240 - nw) / 2, y + 10 + (135 - nh) / 2, Theme::textMuted);
        }
        caption(i, x, y);
    }
    SDL_RenderSetClipRect(r, nullptr);
    int totalRows = (total + 2) / 3;
    int contentH = std::max(0, totalRows * gridRowH - gridGapY);
    drawScrollbar(r, Theme::screenW - 12, gridTop, gridViewH, contentH, sc);
}

// Eased progress [0,1] for a chat bubble's fade + upward-slide intro. `born` is
// the SDL_GetTicks() stamp taken when the bubble first appeared on-screen; 0
// means it was loaded from disk / already settled, so it renders fully at once.
static float bubbleIntro(Uint32 born, Uint32 now) {
    if (born == 0)   return 1.0f;
    if (now <= born) return 0.0f;
    const Uint32 DUR = 220;  // ms
    Uint32 dt = now - born;
    if (dt >= DUR) return 1.0f;
    float inv = 1.0f - (float)dt / (float)DUR;
    return 1.0f - inv * inv * inv;   // easeOutCubic
}

// Returns `c` with its alpha scaled by f in [0,1] (for fade-in blending).
static SDL_Color withAlpha(SDL_Color c, float f) {
    c.a = (Uint8)((float)c.a * f);
    return c;
}

static bool hasChatImage(const AppState& state) {
    for (const Message& message : state.messages) {
        if (!message.imagePath.empty()) return true;
    }
    return false;
}

// Down chevron drawn with strokes (no dependency on a font glyph).
static void drawChevronDown(SDL_Renderer* r, int cx, int cy, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLine(r, cx - 5, cy - 2, cx, cy + 3);
    SDL_RenderDrawLine(r, cx, cy + 3, cx + 5, cy - 2);
    SDL_RenderDrawLine(r, cx - 5, cy - 1, cx, cy + 4);
    SDL_RenderDrawLine(r, cx, cy + 4, cx + 5, cy - 1);
}

// Right chevron (">") — signals "opens another screen", vs the down chevron
// which signals a dropdown/expand.
static void drawChevronRight(SDL_Renderer* r, int cx, int cy, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLine(r, cx - 2, cy - 5, cx + 3, cy);
    SDL_RenderDrawLine(r, cx + 3, cy, cx - 2, cy + 5);
    SDL_RenderDrawLine(r, cx - 1, cy - 5, cx + 4, cy);
    SDL_RenderDrawLine(r, cx + 4, cy, cx - 1, cy + 5);
}

// Left chevron ("<") — the RTL mirror of the right chevron ("opens a screen").
static void drawChevronLeft(SDL_Renderer* r, int cx, int cy, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLine(r, cx + 2, cy - 5, cx - 3, cy);
    SDL_RenderDrawLine(r, cx - 3, cy, cx + 2, cy + 5);
    SDL_RenderDrawLine(r, cx + 1, cy - 5, cx - 4, cy);
    SDL_RenderDrawLine(r, cx - 4, cy, cx + 1, cy + 5);
}

// Advance a gliding selection highlight toward a target rect and return the current
// (animated) rect. Snaps when `key` changes (a different list/screen) so it doesn't
// fly across from an unrelated layout. Call once per frame from the active list.
static SDL_Rect glideHover(HoverAnim& h, int key, int tx, int ty, int tw, int th) {
    if (h.key != key) {   // new context (screen change): snap, don't fly across layouts
        h.x = (float)tx; h.y = (float)ty; h.w = (float)tw; h.h = (float)th; h.key = key;
    } else {
        float dx = tx - h.x; if (dx < 0) dx = -dx;
        float dy = ty - h.y; if (dy < 0) dy = -dy;
        // A wrap-around (big VERTICAL jump within the same column) glides FASTER, so
        // it stays fluid yet keeps up with fast auto-repeat and settles on the right
        // element. Small moves and the pane->sidebar slide keep the gentle speed.
        float e = (dy > th * 3.0f && dx < tw) ? 0.55f : 0.35f;
        h.x += (tx - h.x) * e; h.y += (ty - h.y) * e;
        h.w += (tw - h.w) * e; h.h += (th - h.h) * e;
    }
    return SDL_Rect{ (int)(h.x + 0.5f), (int)(h.y + 0.5f), (int)(h.w + 0.5f), (int)(h.h + 0.5f) };
}

static void drawGlideHighlight(SDL_Renderer* r, const SDL_Rect& g, int radius) {
    drawRoundedRect(r, g.x, g.y, g.w, g.h, radius, Theme::accentCyan);
    drawRoundedRect(r, g.x - 1, g.y - 1, g.w + 2, g.h + 2, radius + 1, Theme::accentCyan);
}

// Bold left/right chevron for the full-screen viewer's edge browse zones (dir -1/+1).
static void drawViewerArrow(SDL_Renderer* r, int cx, int cy, int dir, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    const int s = 17;
    for (int t = 0; t < 3; ++t) {   // a little thickness
        SDL_RenderDrawLine(r, cx - dir * s, cy - s + t, cx + dir * s, cy + t);
        SDL_RenderDrawLine(r, cx + dir * s, cy + t, cx - dir * s, cy + s + t);
    }
}

static void drawHeader(SDL_Renderer* r, const FontChain& font, int paneX, int paneW,
                       const std::string& title, SDL_Color titleColor) {
    fillRect(r, paneX, 0, paneW, Theme::headerH, Theme::bgDeep);
    fillRect(r, paneX, Theme::headerH - 1, paneW, 1, Theme::accentMuted);
    drawTextRTL(r, font, title, paneX + 40, paneX + paneW - 40, 20, titleColor);
}

struct Hint { const char* btn; SDL_Color color; const char* label; };

// The shoulder buttons are rectangular on a Switch; the face buttons are round.
// Drawing ZL/ZR as circles is simply the wrong hardware.
static bool isShoulderBtn(const char* b) {
    return std::strcmp(b, "L")  == 0 || std::strcmp(b, "R")  == 0
        || std::strcmp(b, "ZL") == 0 || std::strcmp(b, "ZR") == 0;
}

// Unified control bar (replaces the 4 copy-pasted footers).
// A hint with an empty label is a paired icon (e.g. "ZL" then "ZR Zoom"): the
// next icon tucks in right after it instead of starting a new column.
static void drawControlBar(SDL_Renderer* r, const FontChain& small, int paneX, int paneW,
                           const std::vector<Hint>& hints) {
    int footerY = Theme::screenH - Theme::inputH;
    fillRect(r, paneX, footerY, paneW, Theme::inputH, Theme::bgSidebar);
    fillRect(r, paneX, footerY, paneW, 1, Theme::accentMuted);
    int cy = footerY + Theme::inputH / 2;
    int x = paneX + 40;
    for (const Hint& h : hints) {
        bool shoulder = isShoulderBtn(h.btn);
        // Half-widths mirror gfx.cpp: the circle has r = 13, the shoulder is 32 x 18.
        int halfW = shoulder ? 16 : 13;
        if (shoulder) drawShoulderButtonIcon(r, small, h.btn, x, cy, h.color);
        else          drawButtonIcon(r, small, h.btn, x, cy, h.color);
        if (h.label[0] == '\0') { x += halfW * 2 + 8; continue; }
        int tw = 0, th = 0;
        measureText(small, h.label, &tw, &th);
        drawText(r, small, h.label, x + halfW + 7, cy - th / 2 - 1, Theme::textPrimary);
        x += halfW + 7 + tw + 44;
    }
}

// ---- Toast notifications ---------------------------------------------------

void showToast(AppState& state, const std::string& text, SDL_Color color) {
    if (text.empty()) return;
    state.toastText  = text;
    state.toastColor = color;
    state.toastBorn  = SDL_GetTicks();
    // Longer messages linger a little longer so they stay readable.
    Uint32 dur = 2200 + (Uint32)std::min<size_t>(text.size(), 80) * 20;
    state.toastUntil = state.toastBorn + dur;
}

// Floating pill drawn last, above every screen. Fades in (150 ms) then out
// (300 ms), and clears itself once expired.
static void drawToast(SDL_Renderer* r, const Fonts& fonts, AppState& state) {
    if (state.toastText.empty() || state.toastUntil == 0) return;
    Uint32 now = SDL_GetTicks();
    if (now >= state.toastUntil) { state.toastText.clear(); state.toastUntil = 0; return; }

    float a = 1.0f;
    Uint32 age = now - state.toastBorn;
    Uint32 left = state.toastUntil - now;
    if (age < 150)  a = age / 150.0f;
    if (left < 300) a = std::min(a, left / 300.0f);
    a = std::max(0.0f, std::min(1.0f, a));

    const FontChain& small = fonts.small;
    int tw = 0, th = 0;
    measureText(small, state.toastText, &tw, &th);
    const int padX = 22, padY = 12, stripe = 4;
    int w = tw + padX * 2 + stripe;
    int h = th + padY * 2;
    int x = (Theme::screenW - w) / 2;
    int y = Theme::screenH - Theme::inputH - h - 18;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_Color fill = Theme::bgElevated; fill.a = (Uint8)(238 * a);
    fillRoundedRect(r, x, y, w, h, 10, fill);
    SDL_Color border = state.toastColor; border.a = (Uint8)(255 * a);
    drawRoundedRect(r, x, y, w, h, 10, border);
    SDL_Color acc = state.toastColor; acc.a = (Uint8)(255 * a);
    fillRoundedRect(r, x, y + 6, stripe, h - 12, stripe / 2, acc);
    drawText(r, small, state.toastText, x + stripe + padX, y + padY - 1, Theme::textPrimary, (Uint8)(255 * a));
}

// The single cross-pane selection highlight (menu lists, image grids, and the
// sidebar). Glides between the focused element even across the pane divider. Called
// at the end of renderApp AND before the Pairing screen's early return (otherwise
// the sidebar hover would never draw on the Pairing screen).
static void drawUnifiedHover(SDL_Renderer* renderer, AppState& state, Screen bg, int mainPaneX, int mainPaneW) {
    const int sxo = state.sidebarOffset;
    SDL_Rect t{}; int rad = 6; bool have = false;
    if (state.sidebarActive) {
        int tx = 15 + sxo, ty = 0, tw = Theme::sidebarW - 30, th = 0; rad = 8;
        if (state.sidebarSelection == 0) { ty = Layout::modelBtnY; th = Layout::modelBtnH; }
        else if (state.sidebarSelection == 1) {
            int vis = state.conversations.empty() ? 0 : std::max(0, state.conversationSelection - convFirst(state));
            ty = Layout::convListY + vis * Layout::convRowH;
            th = Layout::convCardH; rad = 6;
        } else if (state.sidebarSelection == 2) {
            ty = Layout::bottomBtnY; th = Layout::bottomBtnH; tw = Layout::bottomBtnW;
            tx = (state.sidebarBottomSelection == 0 ? 15 : 168) + sxo;
        }
        if (th > 0) { t = SDL_Rect{ tx, ty, tw, th }; have = true; }
    } else {
        int mx = mainPaneX + 40, mw = mainPaneW - 80;
        if (bg == Screen::Options)          { t = SDL_Rect{ mx, Layout::optBaseY + state.menuSelection * Layout::optStep, mw, Layout::optCardH }; rad = 8; have = true; }
        else if (bg == Screen::Models)      { t = SDL_Rect{ mx, Layout::modBaseY + state.modelSelection * Layout::modStep, mw, Layout::modRowH }; have = true; }
        else if (bg == Screen::ImageEngine) { t = SDL_Rect{ mx, Layout::modBaseY + state.imageEngineSelection * Layout::modStep, mw, Layout::modRowH }; have = true; }
        else if (bg == Screen::Languages) {
            int firstL = langFirst(state);
            if (state.languageSelection >= firstL && state.languageSelection < firstL + Layout::langVisible)
                { t = SDL_Rect{ mx, Layout::langBaseY + (state.languageSelection - firstL) * Layout::langStep, mw, Layout::langRowH }; have = true; }
        }
        else if (bg == Screen::Gallery || bg == Screen::Screenshots) {
            bool gal = (bg == Screen::Gallery);
            int cnt = gal ? (int)state.galleryImages.size() : (int)state.screenshotEntries.size();
            if (cnt > 0) {
                int sel = gal ? state.gallerySelection : state.screenshotSelection;
                float sc = gal ? state.galView.scroll : state.scrView.scroll;
                int gx = gridBaseX(mainPaneX, mainPaneW);
                t = SDL_Rect{ gx + (sel % 3) * (Layout::gridCardW + Layout::gridGapX),
                              Layout::gridTop + (sel / 3) * Layout::gridRowH - (int)(sc + 0.5f),
                              Layout::gridCardW, Layout::gridCardH };
                rad = 8; have = true;
            }
        }
    }
    if (have) drawGlideHighlight(renderer, glideHover(state.hover, (int)bg, t.x, t.y, t.w, t.h), rad);
    else      state.hover.key = -1;   // no target: snap next time
}

// ---- Main rendering --------------------------------------------------------

void renderApp(SDL_Renderer* renderer, const Fonts& fonts, SDL_Texture* qrTexture, AppState& state) {
    const int width = Theme::screenW;
    const int chatAreaTop = Theme::headerH;
    const int chatAreaH = Theme::screenH - Theme::headerH - Theme::inputH;

    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    const int mainPaneW = width - mainPaneX;

    // Per-glyph fallback means one chain renders every script correctly, so the
    // old "pick a font for the active language" distinction is gone: body/small
    // are simply the two size chains.
    const FontChain& font  = fonts.body;
    const FontChain& small = fonts.small;
    const FontChain& bodyFont  = fonts.body;
    const FontChain& bodySmall = fonts.small;

    SDL_SetRenderDrawColor(renderer, Theme::bgDeep.r, Theme::bgDeep.g, Theme::bgDeep.b, 255);
    SDL_RenderClear(renderer);
    // Thumbnails: read at most 2 cached ones off the SD this frame, then advance
    // the pipeline (sliced reads + uploads for images not yet thumbnailed).
    beginThumbnailFrame(2);
    pumpThumbnailPipeline(renderer);

    // ==========================================================
    //  1. SIDEBAR
    // ==========================================================
    const int sx = state.sidebarOffset;  // horizontal offset (slide animation)
    fillRect(renderer, sx, 0, Theme::sidebarW, Theme::screenH, Theme::bgSidebar);
    fillRect(renderer, Theme::sidebarW - 1 + sx, 0, 1, Theme::screenH, Theme::accentMuted);
    // Header divider, aligned with the main pane's header line (drawHeader) so
    // the two form one continuous rule across the top of the screen.
    fillRect(renderer, sx, Theme::headerH - 1, Theme::sidebarW, 1, Theme::accentMuted);

    SDL_Texture* logoTex = getOrLoadImageTexture(renderer, "romfs:/logo.png");
    if (logoTex) {
        int imgW = 0, imgH = 0;
        SDL_QueryTexture(logoTex, nullptr, nullptr, &imgW, &imgH);
        SDL_Rect dst = fitRect(imgW, imgH, 30 + sx, 15, Theme::sidebarW - 60, Theme::headerH - 30);
        SDL_RenderCopy(renderer, logoTex, nullptr, &dst);
    } else {
        fillRoundedRect(renderer, 15 + sx, 12, 40, 40, 8, Theme::accentCyan);
        drawText(renderer, font, "NX", 22 + sx, 19, Theme::bgDeep);
        drawText(renderer, font, "ChatNX", 68 + sx, 18, Theme::textPrimary);
    }

    // Model selector (below the header divider)
    drawTextRTL(renderer, bodySmall, uiText(state.config, "selected_model_label"), 20 + sx, Theme::sidebarW - 20 + sx, 80, Theme::textMuted);
    fillRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8, Theme::bgCard);
    drawRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8, Theme::accentMuted);
    drawTextEllipsized(renderer, small, state.config.model, 30 + sx, Layout::modelBtnY + 14,
                       Theme::sidebarW - 75, Theme::textAccent);
    drawChevronDown(renderer, Theme::sidebarW - 30 + sx, Layout::modelBtnY + Layout::modelBtnH / 2, Theme::textSecondary);

    // Conversation list
    drawTextRTL(renderer, bodySmall, uiText(state.config, "conversations"), 20 + sx, Theme::sidebarW - 20 + sx, 160, Theme::textMuted);
    if (state.conversations.empty()) {
        drawTextRTL(renderer, small, uiText(state.config, "none_saved"), 30 + sx, Theme::sidebarW - 20 + sx, Layout::convListY + 10, Theme::textMuted);
    } else {
        int first = convFirst(state);
        for (int i = first; i < (int)state.conversations.size() && i < first + Layout::convVisible; ++i) {
            const Conversation& c = state.conversations[i];
            int rowY = Layout::convListY + (i - first) * Layout::convRowH;
            bool active = (c.id == state.conversationId);
            SDL_Color itemBg = active ? Theme::bgElevated : Theme::bgSidebar;
            fillRoundedRect(renderer, 15 + sx, rowY, Theme::sidebarW - 30, Layout::convCardH, 6, itemBg);
            if (active) fillRect(renderer, 15 + sx, rowY + 8, 3, 36, Theme::accentCyan);

            drawTextEllipsized(renderer, small, c.title, 30 + sx, rowY + 8, Theme::sidebarW - 55, Theme::textPrimary);
            // Ellipsized like the title above: a localized stamp can be longer
            // than the ISO one it replaces (07/15/2026 09:30 PM vs 2026-07-15 21:30).
            drawTextEllipsized(renderer, bodySmall, formatTimestamp(state.config, c.updated),
                               30 + sx, rowY + 30, Theme::sidebarW - 55, Theme::textMuted);
        }
        int convAreaH = Layout::convVisible * Layout::convRowH - 6;
        int totalConvH = (int)state.conversations.size() * Layout::convRowH;
        int scrollOffset = convFirst(state) * Layout::convRowH;
        drawScrollbar(renderer, Theme::sidebarW - 12 + sx, Layout::convListY, convAreaH, totalConvH, scrollOffset);
    }

    // Bottom action bar (top edge aligned with the main input bar)
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW, Theme::screenH - Layout::bottomBarY, Theme::bgSidebar);
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW - 1, 1, Theme::accentMuted);
    drawSwitchActionButton(renderer, small, "X", uiText(state.config, "new"),
                           15 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnX, false);
    drawSwitchActionButton(renderer, small, "+", uiText(state.config, "options"),
                           168 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnSystem, false);


    // Contextual "Y: edit" hint
    if (state.sidebarActive && state.sidebarSelection == 1 && !state.conversations.empty()) {
        int cyY = 604;
        drawButtonIcon(renderer, small, "Y", 35 + sx, cyY, Theme::btnY);
        int dh = 0; measureText(small, uiText(state.config, "edit"), nullptr, &dh);
        drawText(renderer, small, uiText(state.config, "edit"), 58 + sx, cyY - dh / 2 - 1, Theme::textPrimary);
    }

    // Dim the sidebar when focus is NOT in it (mirror of the main-pane dim).
    if (state.sidebarDim > 0.0f) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        Uint8 alpha = (Uint8)(120 * state.sidebarDim);
        fillRect(renderer, sx, 0, Theme::sidebarW, Theme::screenH, SDL_Color{0, 0, 0, alpha});
    }

    // ==========================================================
    //  2. MAIN PANEL
    // ==========================================================

    // When the conversation modal is open, draw the screen it was opened FROM
    // behind it (a real z-index), instead of forcing the chat underneath.
    Screen bg = state.screen;
    if (bg == Screen::ConversationMenu || bg == Screen::ConfirmDelete)
        bg = state.dialogReturnScreen;

    if (bg == Screen::Pairing) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "config_required"), Theme::textAccent);
        
        int cardY = 110;
        int cardH = 388;
        fillRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::accentMuted);

        std::string ip = state.localIP.empty() ? getLocalIP() : state.localIP;
        std::string urlStr = "http://" + ip + ":8080";

        // Left column: QR code + URL
        int qrSize = 220;
        int qrX = mainPaneX + 80;
        int qrY = cardY + 40;
        bool noWifi = (ip == "127.0.0.1" || ip.empty());

        if (noWifi) {
            std::vector<std::string> lines = wrapText(small, uiText(state.config, "pair_no_wifi"), qrSize - 10);
            int ly = qrY + (qrSize - (int)lines.size() * 22) / 2;
            for (const std::string& ln : lines) {
                int tw = 0; measureText(small, ln, &tw, nullptr);
                drawText(renderer, small, ln, qrX + (qrSize - tw) / 2, ly, Theme::warning);
                ly += 22;
            }
        } else if (qrTexture) {
            SDL_Rect qrDst{qrX, qrY, qrSize, qrSize};
            SDL_RenderCopy(renderer, qrTexture, nullptr, &qrDst);
        } else {
            int tw = 0, th = 0;
            const char* loadingStr = uiText(state.config, "pair_downloading");
            measureText(small, loadingStr, &tw, &th);
            drawText(renderer, small, loadingStr, qrX + (qrSize - tw) / 2, qrY + (qrSize - th) / 2, Theme::textMuted);
        }

        int leftTextY = qrY + qrSize + 25;
        if (!noWifi) {
            // Keep this block inside the left column (roughly the QR width) so the
            // "or open this address" sentence wraps instead of bleeding into the
            // right-hand instructions.
            int leftColW = qrSize + 30;
            int ly = leftTextY;
            for (const std::string& ln : wrapText(small, uiText(state.config, "pair_or_open"), leftColW)) {
                drawTextRTL(renderer, small, ln, qrX, qrX + leftColW, ly, Theme::textSecondary);
                ly += 22;
            }
            drawText(renderer, small, urlStr, qrX, ly + 2, Theme::accentCyan);
        }

        // Right column: numbered setup steps + live connection status. Rendered as
        // a dynamic vertical flow — each step wraps to the column width and the
        // cursor advances by the lines actually drawn — so nothing collides in any
        // language. Step 3 (where to create the token) is drawn in the accent colour
        // so the URL people keep asking about stands out from the flow.
        int rightColX = mainPaneX + 390;
        int rightColW = mainPaneW - 450;
        int ty = cardY + 40;

        drawTextRTL(renderer, font, uiText(state.config, "pair_title"), rightColX, rightColX + rightColW, ty, Theme::textAccent);
        ty += 52;

        const char* stepKeys[] = { "pair_step1", "pair_step2", "pair_step3", "pair_step4" };
        for (int s = 0; s < 4; ++s) {
            SDL_Color col = (s == 2) ? Theme::accentCyan : Theme::textPrimary;  // highlight the "create token" step
            for (const std::string& ln : wrapText(small, uiText(state.config, stepKeys[s]), rightColW)) {
                drawTextRTL(renderer, small, ln, rightColX, rightColX + rightColW, ty, col);
                ty += 26;
            }
            ty += 14;  // gap between steps
        }

        int statusY = ty + 18;
        drawTextRTL(renderer, small, uiText(state.config, "pair_status"), rightColX, rightColX + rightColW, statusY, Theme::textSecondary);

        const char* statusText;
        SDL_Color statusColor;
        if (!isPairingServerRunning()) {
            statusText = uiText(state.config, "pair_srv_inactive");
            statusColor = Theme::error;
        } else {
            switch (getPairingServerStatus()) {
                case PairingServerStatus::Connected:
                    statusText = uiText(state.config, "pair_connected"); statusColor = Theme::accentCyan; break;
                case PairingServerStatus::Received:
                    statusText = uiText(state.config, "pair_received");  statusColor = Theme::success;   break;
                case PairingServerStatus::ErrorInvalid:
                    statusText = uiText(state.config, "pair_invalid");   statusColor = Theme::error;     break;
                case PairingServerStatus::Waiting:
                default:
                    statusText = uiText(state.config, "pair_waiting");   statusColor = Theme::warning;   break;
            }
        }
        drawTextRTL(renderer, small, statusText, rightColX, rightColX + rightColW, statusY + 22, statusColor);

        // Below the card: PC users can skip the QR flow entirely and just edit the
        // config file on the SD card.
        {
            int noteY = cardY + cardH + 14;
            for (const std::string& ln : wrapText(small, uiText(state.config, "pair_config_file"), mainPaneW - 120)) {
                int tw = 0; measureText(small, ln, &tw, nullptr);
                drawText(renderer, small, ln, mainPaneX + (mainPaneW - tw) / 2, noteY, Theme::textMuted);
                noteY += 22;
            }
        }

        // Bottom hints (control bar)
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"Y", Theme::btnY, uiText(state.config, "enter_token")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

        if (state.screen == Screen::Pairing) {   // no conversation modal over it
            // Dim the main pane when the sidebar is focused, like every other screen.
            if (state.chatFadeOpacity > 0.0f) {
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                Uint8 alpha = (Uint8)(120 * state.chatFadeOpacity);
                fillRect(renderer, mainPaneX, 0, width - mainPaneX, Theme::screenH, SDL_Color{0, 0, 0, alpha});
            }
            drawUnifiedHover(renderer, state, Screen::Pairing, mainPaneX, mainPaneW);   // this screen returns early
            drawToast(renderer, fonts, state);
            SDL_RenderPresent(renderer);
            return;
        }
        // else: the conversation modal is open over pairing -> fall through so the
        // dim + dialog overlay draw on top of the pairing content.
    }

    // ─── CHAT ───
    if (state.screen == Screen::ImageViewer) {
        fillRect(renderer, 0, 0, Theme::screenW, Theme::screenH, SDL_Color{0, 0, 0, 255});
        SDL_Texture* imgTex = getOrLoadImageTexture(renderer, state.imageViewerPath);
        if (imgTex) {
            int imgW = 0, imgH = 0;
            SDL_QueryTexture(imgTex, nullptr, nullptr, &imgW, &imgH);
            SDL_Rect dst = fitRect(imgW, imgH, 18, 18, Theme::screenW - 36, Theme::screenH - 96);
            if (state.viewerZoom != 1.0f) {   // ZR/ZL zoom, scaled around the image centre
                int cx = dst.x + dst.w / 2, cy = dst.y + dst.h / 2;
                dst.w = (int)(dst.w * state.viewerZoom);
                dst.h = (int)(dst.h * state.viewerZoom);
                dst.x = cx - dst.w / 2; dst.y = cy - dst.h / 2;
            }
            // Pan (D-pad/stick when zoomed), clamped to the image edges so panning
            // never reveals black past the picture.
            int maxPanX = std::max(0, (dst.w - (Theme::screenW - 36)) / 2);
            int maxPanY = std::max(0, (dst.h - (Theme::screenH - 96)) / 2);
            state.viewerPanX = std::max((float)-maxPanX, std::min(state.viewerPanX, (float)maxPanX));
            state.viewerPanY = std::max((float)-maxPanY, std::min(state.viewerPanY, (float)maxPanY));
            dst.x += (int)state.viewerPanX;
            dst.y += (int)state.viewerPanY;
            dst.x += (int)state.viewerSlide;   // next/prev slide-in transition
            SDL_RenderCopy(renderer, imgTex, nullptr, &dst);
        }
        // Which list is the viewer paging through, and where are we in it?
        bool shotP = (state.imageViewerReturn == Screen::Screenshots);
        bool galP  = (state.imageViewerReturn == Screen::Gallery);
        int cur = 0, tot = 0;
        if (shotP)      { cur = state.screenshotSelection + 1; tot = (int)state.screenshotEntries.size(); }
        else if (galP)  { cur = state.gallerySelection + 1;    tot = (int)state.galleryImages.size(); }
        else if (state.imageViewerReturn == Screen::Chat) {
            int seen = 0;
            for (int i = 0; i < (int)state.messages.size(); ++i)
                if (!state.messages[i].imagePath.empty()) { ++seen; ++tot; if (i == state.selectedImageMessage) cur = seen; }
        }
        bool browsable = tot > 1;

        // Edge browse arrows, hugging the screen edges.
        if (browsable) {
            SDL_Color arr = {230, 232, 238, 205};
            int ay = (Theme::screenH - Theme::inputH) / 2;
            drawViewerArrow(renderer, 32, ay, -1, arr);
            drawViewerArrow(renderer, Theme::screenW - 32, ay, +1, arr);
        }

        if (shotP) {
            drawControlBar(renderer, small, 0, Theme::screenW, {
                {"A", Theme::btnA, uiText(state.config, "choose")},
                {"B", Theme::btnB, uiText(state.config, "back")},
                {"ZL", Theme::btnSystem, ""}, {"ZR", Theme::btnSystem, uiText(state.config, "zoom")},
            });
        } else if (galP) {
            drawControlBar(renderer, small, 0, Theme::screenW, {
                {"A", Theme::btnA, uiText(state.config, "go_to_chat")},
                {"B", Theme::btnB, uiText(state.config, "back")},
                {"ZL", Theme::btnSystem, ""}, {"ZR", Theme::btnSystem, uiText(state.config, "zoom")},
            });
        } else {
            drawControlBar(renderer, small, 0, Theme::screenW, {
                {"B", Theme::btnB, uiText(state.config, "back")},
                {"ZL", Theme::btnSystem, ""}, {"ZR", Theme::btnSystem, uiText(state.config, "zoom")},
            });
        }
        // Position counter (current / total), centred in the footer over the bar.
        if (browsable) {
            char cnt[32]; snprintf(cnt, sizeof(cnt), "%d / %d", cur, tot);
            int cw = 0, ch = 0; measureText(small, cnt, &cw, &ch);
            drawText(renderer, small, cnt, (Theme::screenW - cw) / 2,
                     Theme::screenH - Theme::inputH / 2 - ch / 2, Theme::textSecondary);
        }
        drawToast(renderer, fonts, state);
        SDL_RenderPresent(renderer);
        return;
    }

    if (bg == Screen::Chat) {
        Uint32 now = SDL_GetTicks();
        drawHeader(renderer, font, mainPaneX, mainPaneW, state.conversationTitle, Theme::textAccent);
        // The AI "thinking" state is now an in-chat typing bubble (three bouncing
        // dots), not a header badge. Voice transcription keeps a header badge
        // because there is no bubble to attach it to yet.
        if (state.sttBusy.load()) {
            int th = 0; measureText(small, uiText(state.config, "mic_transcribing"), nullptr, &th);
            drawText(renderer, small, uiText(state.config, "mic_transcribing"), width - 230, Theme::headerH / 2 - th / 2, Theme::accentCyan);
        }

        SDL_Rect clip{mainPaneX, chatAreaTop, mainPaneW, chatAreaH};
        SDL_RenderSetClipRect(renderer, &clip);

        const int chatPadX = 40;
        const int maxBubbleW = 680;
        int totalHeight = 20;  // top padding (matches the +20 start offset below)
        for (const Message& m : state.messages)
            totalHeight += messageHeight(bodyFont, m, maxBubbleW) + 15;  // bubble + inter-bubble gap

        // The typing indicator is a transient UI-only bubble shown while a request
        // for the CURRENT conversation is in flight. Counting its height here lets
        // the scrollbar and the auto-scroll-to-bottom reveal it like a real bubble.
        const int typingBubbleH = 52;
        bool typingVisible = state.busy.load()
            && (state.pendingConvId.empty() || state.pendingConvId == state.conversationId);
        if (typingVisible) totalHeight += typingBubbleH + 15;

        totalHeight += 20;     // bottom breathing room so the last bubble clears the input bar

        int maxScroll = std::max(0, totalHeight - chatAreaH);
        state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));
        state.chatMaxScroll = maxScroll;  // let the momentum loop clamp against this

        if (state.messages.empty()) {
            const char* w1 = uiText(state.config, "welcome");
            const char* w2 = uiText(state.config, "start");
            int tw1 = 0, tw2 = 0;
            measureText(bodyFont, w1, &tw1, nullptr);
            measureText(bodySmall, w2, &tw2, nullptr);
            drawText(renderer, bodyFont, w1, mainPaneX + (mainPaneW - tw1) / 2, 250, Theme::textPrimary);
            drawText(renderer, bodySmall, w2, mainPaneX + (mainPaneW - tw2) / 2, 295, Theme::textMuted);
        } else {
            int y = chatAreaTop + 20 - state.scrollOffset;
            SDL_Rect selImgRect{}; bool haveSelImg = false;
            for (int msgIndex = 0; msgIndex < (int)state.messages.size(); ++msgIndex) {
                const Message& m = state.messages[msgIndex];
                bool user    = m.role == "user";
                bool isError = m.role == "error";
                std::string label = user ? uiText(state.config, "you")
                                  : (isError ? uiText(state.config, "error_label")
                                             : uiText(state.config, "assistant_label"));
                if (!m.timestamp.empty()) label += "  " + formatTimestamp(state.config, m.timestamp);

                int lwLabel = 0;
                measureText(bodySmall, label.c_str(), &lwLabel, nullptr);
                std::vector<std::string> lines = wrapText(bodyFont, m.text, maxBubbleW - 36);
                bool msgRTL = textIsRTL(m.text);   // right-align an Arabic/Hebrew reply inside its bubble
                int actualMaxW = lwLabel;
                for (const std::string& line : lines) {
                    int lw = 0; measureText(bodyFont, line.c_str(), &lw, nullptr);
                    if (lw > actualMaxW) actualMaxW = lw;
                }
                int diw = 0, dih = 0;
                if (!m.imagePath.empty()) chatImageSize(m.imagePath, diw, dih);
                int minBubbleW = m.imagePath.empty() ? 120 : (diw + 36);
                int bubbleW = std::max(minBubbleW, actualMaxW + 36);
                int bubbleH = 32 + (int)lines.size() * 27;
                if (!m.imagePath.empty()) bubbleH += dih + 15;
                int x = user ? width - bubbleW - chatPadX - 10 : mainPaneX + chatPadX;
                SDL_Color bg = user ? Theme::bubbleUser : (isError ? Theme::errorBg : Theme::bubbleAssist);

                // Intro animation: a fresh bubble fades in and slides up into place.
                // The layout cursor `y` still advances by the settled height, so only
                // the visual draw is offset and the scroll math stays exact.
                float intro  = bubbleIntro(m.born, now);
                Uint8 introA = (Uint8)(255.0f * intro);
                int   by     = y + (int)((1.0f - intro) * 14.0f);

                fillRoundedRect(renderer, x, by, bubbleW, bubbleH, Theme::borderR, withAlpha(bg, intro));
                if (!user && !isError) drawRoundedRect(renderer, x, by, bubbleW, bubbleH, Theme::borderR, withAlpha(Theme::accentMuted, intro));

                drawTextAligned(renderer, bodySmall, label, x + 18, x + bubbleW - 18, by + 8, user ? Theme::textAccent : Theme::accentCyan, msgRTL, introA);
                int textY = by + 32;
                for (const std::string& line : lines) {
                    drawTextAligned(renderer, bodyFont, line, x + 18, x + bubbleW - 18, textY, Theme::textPrimary, msgRTL, introA);
                    textY += 27;
                }
                if (!m.imagePath.empty()) {
                    SDL_Texture* imgTex = getOrLoadImageTexture(renderer, m.imagePath);
                    if (imgTex) {
                        SDL_Rect dstRect{ x + 18, textY + 5, diw, dih };
                        SDL_SetTextureAlphaMod(imgTex, introA);
                        SDL_RenderCopy(renderer, imgTex, nullptr, &dstRect);
                        SDL_SetTextureAlphaMod(imgTex, 255);
                        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                        SDL_Color border = Theme::accentMuted; border.a = introA;
                        SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);
                        SDL_RenderDrawRect(renderer, &dstRect);
                        // The selected-image outline is drawn once, gliding, after the loop.
                        if (state.selectedImageMessage == msgIndex) { selImgRect = dstRect; haveSelImg = true; }
                    }
                }
                y += bubbleH + 15;
            }

            // Typing indicator: an assistant bubble with three bouncing dots, shown
            // while a request for THIS conversation is in flight. It is drawn by the
            // UI only (no Message is inserted), so scroll/store/result-routing are
            // untouched; when the answer lands, busy clears and the real bubble fades
            // in exactly where the dots were.
            if (typingVisible) {
                float intro = bubbleIntro(state.typingBorn, now);
                int   by    = y + (int)((1.0f - intro) * 14.0f);
                int   tbW   = 92;
                int   x     = mainPaneX + chatPadX;
                fillRoundedRect(renderer, x, by, tbW, typingBubbleH, Theme::borderR, withAlpha(Theme::bubbleAssist, intro));
                drawRoundedRect(renderer, x, by, tbW, typingBubbleH, Theme::borderR, withAlpha(Theme::accentMuted, intro));
                for (int i = 0; i < 3; ++i) {
                    float s   = sinf((float)now / 180.0f - (float)i * 0.7f);
                    float up  = s > 0.0f ? s : 0.0f;                  // half-wave: rise then rest
                    int   cx  = x + 26 + i * 20;
                    int   cy  = by + typingBubbleH / 2 - (int)(up * 6.0f);
                    float dotF = intro * (0.45f + 0.55f * up);        // dim at rest, bright at the peak
                    fillRoundedRect(renderer, cx - 4, cy - 4, 8, 8, 4, withAlpha(Theme::accentCyan, dotF));
                }
                y += typingBubbleH + 15;
            }

            // Gliding outline over the selected chat image (glides between images, and
            // slides with the smooth scroll when cycling with >).
            if (haveSelImg) {
                SDL_Rect g = glideHover(state.chatImgHover, 1, selImgRect.x, selImgRect.y, selImgRect.w, selImgRect.h);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, Theme::accentCyan.r, Theme::accentCyan.g, Theme::accentCyan.b, 255);
                SDL_RenderDrawRect(renderer, &g);
                SDL_Rect outer{ g.x - 3, g.y - 3, g.w + 6, g.h + 6 };
                SDL_RenderDrawRect(renderer, &outer);
            } else {
                state.chatImgHover.key = -1;
            }
        }
        SDL_RenderSetClipRect(renderer, nullptr);
        drawScrollbar(renderer, width - 12, chatAreaTop, chatAreaH, totalHeight, state.scrollOffset);

        // Bottom bar: "write" pad + a compact control reminder.
        int sendY = Theme::screenH - Theme::inputH;
        fillRect(renderer, mainPaneX, sendY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, sendY, mainPaneW, 1, Theme::accentMuted);

        if (state.recording) {
            // Pulsating red REC indicator
            Uint32 elapsed = SDL_GetTicks() - state.recordingStart;
            bool pulse = (elapsed / 500) % 2 == 0;  // blink every 500ms
            SDL_Color recColor = pulse ? Theme::error : SDL_Color{180, 40, 40, 255};

            fillRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::errorBg);
            drawRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::error);

            // Red circle (REC dot)
            int dotCx = mainPaneX + 60;
            int dotCy = sendY + 40;
            fillRoundedRect(renderer, dotCx - 5, dotCy - 5, 10, 10, 5, recColor);

            // "REC" text
            drawText(renderer, small, uiText(state.config, "mic_recording"), dotCx + 14, dotCy - 9, recColor);

            // Elapsed / cap (e.g. "3s / 15s"). The cap is shown so the auto-stop
            // isn't a surprise; the last 3 s turn amber to warn it's about to cut.
            Uint32 maxMs   = (Uint32)MIC_MAX_SECONDS * 1000;
            Uint32 shown   = elapsed > maxMs ? maxMs : elapsed;
            bool   nearEnd = shown + 3000 >= maxMs;
            char timeStr[24];
            snprintf(timeStr, sizeof(timeStr), "%us / %ds", shown / 1000, MIC_MAX_SECONDS);
            int tw = 0; measureText(small, timeStr, &tw, nullptr);
            drawText(renderer, small, timeStr, width - tw - 50, dotCy - 9,
                     nearEnd ? Theme::warning : Theme::textMuted);

            // Progress bar toward the cap, fills left→right along the pill bottom.
            int barPad = 16;
            int barX   = mainPaneX + 30 + barPad;
            int barW   = (mainPaneW - 60) - 2 * barPad;
            int barY   = sendY + 16 + 48 - 9;   // just above the pill's bottom edge
            int barH   = 3;
            fillRect(renderer, barX, barY, barW, barH, Theme::bgDeep);
            int fillW = (int)((float)barW * shown / (float)maxMs);
            if (fillW > 0)
                fillRect(renderer, barX, barY, fillW, barH, nearEnd ? Theme::warning : Theme::error);
        } else {
            fillRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::bgDeep);
            drawRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::accentMuted);
            int cy = sendY + 40;
            drawButtonIcon(renderer, small, "A", mainPaneX + 55, cy, Theme::btnA);
            drawText(renderer, small,
                     state.selectedImageMessage >= 0 ? uiText(state.config, "view_capture") : uiText(state.config, "start"),
                     mainPaneX + 85, cy - 9, Theme::textSecondary);

            // R (Mic) and L (Screenshot) hints
            if (!state.busy.load() && !state.sttBusy.load()) {
                int rightX = width - 45;

                // 1. Draw R (Mic) if available
                if (state.micAvailable) {
                    const char* micText = uiText(state.config, "mic_short");
                    int mw = 0; measureText(small, micText, &mw, nullptr);
                    rightX -= mw;
                    drawText(renderer, small, micText, rightX, cy - 9, Theme::textMuted);
                    rightX -= 25;
                    drawShoulderButtonIcon(renderer, small, "R", rightX, cy, Theme::btnSystem);
                    rightX -= 30; // Spacing between L and R hints
                }

                // 2. Draw L (Screenshot)
                const char* scrText = uiText(state.config, "screenshot_short");
                int sw = 0; measureText(small, scrText, &sw, nullptr);
                rightX -= sw;
                drawText(renderer, small, scrText, rightX, cy - 9, Theme::textMuted);
                rightX -= 25;
                drawShoulderButtonIcon(renderer, small, "L", rightX, cy, Theme::btnSystem);

                if (state.selectedImageMessage < 0 && hasChatImage(state)) {
                    const char* viewText = uiText(state.config, "select_capture");
                    int vw = 0; measureText(small, viewText, &vw, nullptr);
                    rightX -= 30 + vw;
                    drawText(renderer, small, viewText, rightX, cy - 9, Theme::textMuted);
                    rightX -= 24;
                    drawButtonIcon(renderer, small, ">", rightX, cy, Theme::btnSystem);
                }
            }
        }

    // ─── OPTIONS ───
    } else if (bg == Screen::Options) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "options"), Theme::textAccent);

        std::string langName = state.config.language;
        for (const auto& l : LANGUAGES) if (state.config.language == l.code) langName = l.name;
        const char* engineName = state.config.imageDriver.c_str();
        for (const auto& e : IMAGE_ENGINES)
            if (state.config.imageDriver == e.driver && state.config.imageModel == e.model) engineName = e.label;

        // Label + right-aligned value (for settings) or chevron (for actions).
        struct Row { const char* label; std::string value; bool isAction; };
        Row rows[Layout::optCount] = {
            {uiText(state.config, "model"),       state.config.model, false},
            {uiText(state.config, "model_image"), engineName,         false},
            {uiText(state.config, "language"),    langName,           false},
            {uiText(state.config, "usage"),       "",                 true},
            {uiText(state.config, "token"),       "",                 true},
            {uiText(state.config, "gallery"),     "",                 true},
            {uiText(state.config, "quit"),        "",                 true},
        };
        for (int i = 0; i < Layout::optCount; ++i) {
            int yPos = Layout::optBaseY + i * Layout::optStep;
            bool touchFlashing = (state.touchFlashIndex == i && SDL_GetTicks() < state.touchFlashUntil);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::optCardH, 8,
                            touchFlashing ? Theme::bgHover : Theme::bgCard);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::optCardH, 8, Theme::accentMuted);
            // In RTL the whole row mirrors: label on the right, value/chevron on the
            // left (the chevron also flips to point left).
            bool rtl  = uiRTL(state.config);
            int  midY = yPos + Layout::optCardH / 2;
            int  labelY = midY - 13;
            int  cardL = mainPaneX + 68, cardR = width - 60;
            int  labelL, labelR;   // span the label may occupy, aligned to its side
            if (rows[i].isAction) {
                if (rtl) { drawChevronLeft (renderer, mainPaneX + 76, midY, Theme::textMuted); labelL = mainPaneX + 96; labelR = cardR; }
                else     { drawChevronRight(renderer, width - 80,     midY, Theme::textMuted); labelL = cardL;          labelR = width - 96; }
            } else {
                int vw = 0; measureText(bodySmall, rows[i].value.c_str(), &vw, nullptr);
                int maxVW = mainPaneW - 300;
                if (vw > maxVW) vw = maxVW;
                int valueX = rtl ? cardL : (cardR - vw);   // value on the leading side
                drawTextEllipsized(renderer, bodySmall, rows[i].value, valueX, midY - 9, maxVW, Theme::textAccent);
                if (rtl) { labelL = valueX + vw + 16; labelR = cardR; }
                else     { labelL = cardL;            labelR = valueX - 16; }
            }
            int lw = 0; measureText(font, rows[i].label, &lw, nullptr);
            if (lw <= labelR - labelL)
                drawTextAligned(renderer, font, rows[i].label, labelL, labelR, labelY, Theme::textPrimary, rtl);
            else
                drawTextEllipsized(renderer, font, rows[i].label, labelL, labelY, labelR - labelL, Theme::textPrimary);
        }
        
        // Version and developer signature centered at the bottom
        int vw = 0, vh = 0;
        std::string versionStr = "ChatNX v" APP_VERSION_STR;
        measureText(small, versionStr, &vw, &vh);
        drawText(renderer, small, versionStr, mainPaneX + (mainPaneW - vw) / 2, Layout::optSigY, Theme::textMuted);

        int aw = 0, ah = 0;
        std::string authorStr = "by Jonathan8520";
        measureText(small, authorStr, &aw, &ah);
        drawText(renderer, small, authorStr, mainPaneX + (mainPaneW - aw) / 2, Layout::optSigY + vh + 6, Theme::textMuted);

        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── MODELS ───
    } else if (bg == Screen::Models) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "choose_model"), Theme::textAccent);
        // The list ends with a virtual "custom model" row (index MODEL_COUNT): it
        // shows as active whenever the configured model is not one of the built-ins,
        // and its A/tap opens the keyboard so any Puter model ID can be typed by hand.
        bool customModel = true;
        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) customModel = false;
        for (int i = 0; i <= MODEL_COUNT; ++i) {
            bool customRow = (i == MODEL_COUNT);
            int yPos = Layout::modBaseY + i * Layout::modStep;
            bool activeModel = customRow ? customModel : (state.config.model == MODELS[i]);
            SDL_Color itemBg = activeModel ? Theme::bgElevated : Theme::bgCard;
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, Theme::accentMuted);
            std::string label = customRow
                ? (customModel && !state.config.model.empty() ? state.config.model
                                                              : std::string(uiText(state.config, "custom_model")))
                : std::string(MODELS[i]);
            bool rtl = uiRTL(state.config);
            if (rtl) drawTextAligned(renderer, font, label, mainPaneX + 210, width - 70,  yPos + 12, Theme::textPrimary, true);
            else     drawTextAligned(renderer, font, label, mainPaneX + 70,  width - 210, yPos + 12, Theme::textPrimary, textIsRTL(label));
            // Cost badge ($/$$/$$$) and the "active" tag sit on the trailing side —
            // the right in LTR, mirrored to the left in RTL.
            if (!customRow) {
                int tier = MODEL_TIER[i];
                const char* badge = tier == 2 ? "$$$" : (tier == 1 ? "$$" : "$");
                SDL_Color tc = tier == 2 ? Theme::error : (tier == 1 ? Theme::warning : Theme::success);
                int bw = 0; measureText(small, badge, &bw, nullptr);
                drawText(renderer, small, badge, rtl ? (mainPaneX + 70) : (width - 70 - bw), yPos + 16, tc);
            }
            if (activeModel) drawText(renderer, small, uiText(state.config, "active_label"), rtl ? (mainPaneX + 130) : (width - 200), yPos + 16, Theme::success);
        }
        drawText(renderer, small, uiText(state.config, "model_note"), mainPaneX + 40, 600, Theme::textMuted);
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── IMAGE ENGINE ───
    } else if (bg == Screen::ImageEngine) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "model_image"), Theme::textAccent);
        // Built-in engines end with a virtual "custom driver" row (index
        // IMAGE_ENGINE_COUNT) so any Puter image driver ID can be typed by hand.
        bool customDriver = true;
        for (int i = 0; i < IMAGE_ENGINE_COUNT; ++i)
            if (state.config.imageDriver == IMAGE_ENGINES[i].driver
                && state.config.imageModel == IMAGE_ENGINES[i].model) customDriver = false;
        for (int i = 0; i <= IMAGE_ENGINE_COUNT; ++i) {
            bool customRow = (i == IMAGE_ENGINE_COUNT);
            int yPos = Layout::modBaseY + i * Layout::modStep;
            bool active = customRow ? customDriver
                                    : (state.config.imageDriver == IMAGE_ENGINES[i].driver
                                       && state.config.imageModel == IMAGE_ENGINES[i].model);
            SDL_Color itemBg = active ? Theme::bgElevated : Theme::bgCard;
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, Theme::accentMuted);
            std::string label = customRow
                ? (customDriver && !state.config.imageDriver.empty() ? state.config.imageDriver
                                                                     : std::string(uiText(state.config, "custom_driver")))
                : std::string(IMAGE_ENGINES[i].label);
            bool rtl = uiRTL(state.config);
            if (rtl) drawTextAligned(renderer, font, label, mainPaneX + 210, width - 70,  yPos + 12, Theme::textPrimary, true);
            else     drawTextAligned(renderer, font, label, mainPaneX + 70,  width - 210, yPos + 12, Theme::textPrimary, textIsRTL(label));
            if (!customRow) {
                int tier = IMAGE_TIER[i];
                const char* badge = tier == 2 ? "$$$" : (tier == 1 ? "$$" : "$");
                SDL_Color tc = tier == 2 ? Theme::error : (tier == 1 ? Theme::warning : Theme::success);
                int bw = 0; measureText(small, badge, &bw, nullptr);
                drawText(renderer, small, badge, rtl ? (mainPaneX + 70) : (width - 70 - bw), yPos + 16, tc);
            }
            if (active) drawText(renderer, small, uiText(state.config, "active_label"), rtl ? (mainPaneX + 130) : (width - 200), yPos + 16, Theme::success);
        }
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── LANGUAGES ───
    } else if (bg == Screen::Languages) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "response_language"), Theme::textAccent);
        int firstL = langFirst(state);
        for (int i = firstL; i < LANGUAGE_COUNT && i < firstL + Layout::langVisible; ++i) {
            int yPos = Layout::langBaseY + (i - firstL) * Layout::langStep;
            bool activeLang = (state.config.language == LANGUAGES[i].code);
            SDL_Color itemBg = activeLang ? Theme::bgElevated : Theme::bgCard;
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::langRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::langRowH, 6, Theme::accentMuted);
            drawText(renderer, bodyFont, LANGUAGES[i].name, mainPaneX + 70, yPos + 12, Theme::textPrimary);
            if (activeLang) drawText(renderer, small, uiText(state.config, "active_label"), width - 120, yPos + 16, Theme::success);
        }
        int langViewH = Layout::langVisible * Layout::langStep;
        drawScrollbar(renderer, width - 12, Layout::langBaseY, langViewH,
                      LANGUAGE_COUNT * Layout::langStep, firstL * Layout::langStep);

        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── QUOTA ───
    } else if (bg == Screen::Usage) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "usage_title"), Theme::textAccent);

        // Snapshot the fetch-worker fields under the lock; reading them unlocked
        // raced with the worker's write (crash on ARM's weak memory model).
        bool   qBusy   = state.quotaBusy.load();
        bool   qLoaded = false;
        double qAllow  = 0, qRemain = 0;
        NetError    qErrCode = NetError::None;
        std::string qErrDetail;
        std::vector<UsageEntry> qDetails;
        {
            std::lock_guard<std::mutex> lock(state.quotaMutex);
            qLoaded = state.quotaLoaded;
            qAllow  = state.quotaAllowance;
            qRemain = state.quotaRemaining;
            qErrCode   = state.quotaErrorCode;
            qErrDetail = state.quotaApiDetail;
            qDetails   = state.usageDetails;
        }

        // Quota summary card — comfortable spacing. It is fixed; only the details
        // list below it scrolls (usageScroll never offsets this card). The heading
        // and list below are placed from cardY + cardH, so the card can grow.
        int cardY = 92, cardH = 176;
        fillRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::accentMuted);

        // Show cached figures FIRST, even while a refresh is in flight, so
        // re-opening the screen doesn't flash "loading…" over data we already have;
        // the numbers just update silently when the refresh lands. Only a first-ever
        // fetch (no data yet) shows the loading line.
        if (qLoaded) {
            double used = qAllow - qRemain;
            double percent = qAllow > 0 ? used * 100.0 / qAllow : 0;
            char line[160];
            snprintf(line, sizeof(line), "%s : %.1f %%", uiText(state.config, "usage_quota"), percent);
            drawText(renderer, font, line, mainPaneX + 70, cardY + 26, Theme::textPrimary);
            // Puter switched the metering unit from 1e-8 USD to plain "credits"
            // (allowance 1000/month) in Sept 2026 — the figures are already in the
            // display unit, so there is no longer any scaling to undo. Both uiText
            // pointers are fetched first: the language table can be (re)loaded by
            // the first call, and mixing that with a second call inside one
            // snprintf argument list leaves the evaluation order doing the work.
            const char* remainLbl = uiText(state.config, "remaining");
            const char* creditLbl = uiText(state.config, "credits");
            snprintf(line, sizeof(line), "%s : %.1f / %.0f %s", remainLbl,
                     qRemain, qAllow, creditLbl);
            drawText(renderer, small, line, mainPaneX + 70, cardY + 72, Theme::success);

            int barW = mainPaneW - 140;
            fillRoundedRect(renderer, mainPaneX + 70, cardY + 108, barW, 16, 8, Theme::bgDeep);
            int fillW = (int)(barW * std::min(1.0, qAllow > 0 ? used / qAllow : 0));
            if (fillW > 0) fillRoundedRect(renderer, mainPaneX + 70, cardY + 108, fillW, 16, 8, Theme::accentCyan);

            // The allowance renews monthly (Puter names the field monthUsageAllowance
            // and documents a "free monthly allowance"). The API returns no reset
            // date, so state the cadence only — never invent a countdown.
            drawText(renderer, small, uiText(state.config, "quota_monthly"),
                     mainPaneX + 70, cardY + 136, Theme::textMuted);
        } else if (qBusy) {
            drawText(renderer, font, uiText(state.config, "loading_quota"), mainPaneX + 70, cardY + 58, Theme::warning);
        } else {
            std::string qErr = netErrorText(state.config, qErrCode, qErrDetail);
            drawText(renderer, font, qErr, mainPaneX + 70, cardY + 58, Theme::error);
        }

        // Per-resource breakdown (scrollable) — mirrors Puter's dashboard "Usage
        // Details" table. Data comes free with the quota fetch. Y cycles the sort.
        const char* sortKey = state.usageSortMode == 1 ? "sort_amount"
                            : state.usageSortMode == 2 ? "sort_name" : "sort_cost";
        if (state.usageSortMode == 1)
            std::sort(qDetails.begin(), qDetails.end(),
                      [](const UsageEntry& a, const UsageEntry& b) { return a.units > b.units; });
        else if (state.usageSortMode == 2)
            std::sort(qDetails.begin(), qDetails.end(),
                      [](const UsageEntry& a, const UsageEntry& b) { return a.name < b.name; });
        else
            std::sort(qDetails.begin(), qDetails.end(),
                      [](const UsageEntry& a, const UsageEntry& b) { return a.cost > b.cost; });

        int headingY   = cardY + cardH + 18;
        drawText(renderer, font, uiText(state.config, "usage_details"), mainPaneX + 40, headingY, Theme::textAccent);
        {   // current sort mode, right-aligned next to the heading
            std::string sortLbl = std::string(uiText(state.config, "sort")) + " : " + uiText(state.config, sortKey);
            int sw = 0; measureText(small, sortLbl, &sw, nullptr);
            drawText(renderer, small, sortLbl, width - 60 - sw, headingY + 6, Theme::textMuted);
        }

        int listTop    = headingY + 40;
        // Stop clear of the control bar (it starts at screenH - inputH): the old
        // screenH - 72 let the last row bleed 8 px into it.
        int listBottom = Theme::screenH - Theme::inputH - 16;
        int viewH      = listBottom - listTop;
        int rowH       = 32;

        if (qLoaded && !qDetails.empty()) {
            int totalH    = (int)qDetails.size() * rowH;
            int maxScroll = std::max(0, totalH - viewH);
            state.usageScroll = std::max(0, std::min(state.usageScroll, maxScroll));

            int costX  = width - 60;    // right edge of the cost column
            int unitsX = width - 180;   // right edge of the units column
            int nameW  = (unitsX - 90) - (mainPaneX + 50);

            SDL_Rect clip{ mainPaneX + 40, listTop, mainPaneW - 80, viewH };
            SDL_RenderSetClipRect(renderer, &clip);
            int ry = listTop - state.usageScroll;
            for (const UsageEntry& e : qDetails) {
                if (ry + rowH > listTop && ry < listBottom) {
                    std::string nm = e.name;                       // "..._dot_..." -> "..."
                    for (size_t d = nm.find("_dot_"); d != std::string::npos; d = nm.find("_dot_"))
                        nm.replace(d, 5, ".");
                    drawTextEllipsized(renderer, small, nm, mainPaneX + 50, ry + 6, nameW, Theme::textPrimary);

                    char u[32]; snprintf(u, sizeof(u), "%ld", e.units);
                    int uw = 0; measureText(small, u, &uw, nullptr);
                    drawText(renderer, small, u, unitsX - uw, ry + 6, Theme::textSecondary);

                    // Already in credits (see the quota card above): no scaling.
                    // Anything from a credit up is worth noticing on a 1000/month
                    // allowance, so that's where the row switches to the warning colour.
                    double credits = e.cost;
                    char c[32];
                    if (credits >= 1.0) snprintf(c, sizeof(c), "%.1f", credits);
                    else                snprintf(c, sizeof(c), "%.3f", credits);
                    int cw = 0; measureText(small, c, &cw, nullptr);
                    drawText(renderer, small, c, costX - cw, ry + 6, credits >= 1.0 ? Theme::warning : Theme::textMuted);

                    fillRect(renderer, mainPaneX + 50, ry + rowH - 1, mainPaneW - 100, 1, Theme::accentMuted);
                }
                ry += rowH;
            }
            SDL_RenderSetClipRect(renderer, nullptr);
            drawScrollbar(renderer, width - 12, listTop, viewH, totalH, state.usageScroll);
        } else if (qLoaded) {
            drawText(renderer, small, uiText(state.config, "usage_info"), mainPaneX + 40, listTop, Theme::textMuted);
        }

        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "refresh")},
            {"Y", Theme::btnY, uiText(state.config, "sort")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── SCREENSHOTS ───
    } else if (bg == Screen::Screenshots) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "capture_title"), Theme::textAccent);
        int totalScr = (int)state.screenshotEntries.size();
        if (totalScr == 0) {
            drawText(renderer, font, uiText(state.config, "none_saved"), mainPaneX + 70, Layout::scrBaseY + 20, Theme::textMuted);
        } else {
            drawImageGrid(renderer, small, mainPaneX, mainPaneW, totalScr, state.scrView,
                [&](int i) { return getOrLoadScreenshotThumbnail(renderer, state.screenshotEntries[i]); },
                [&](int i, int x, int y) {
                    int tw = 0, th = 0;
                    measureText(small, state.screenshotEntries[i].label.c_str(), &tw, &th);
                    drawText(renderer, small, state.screenshotEntries[i].label, x + 10 + (240 - tw) / 2, y + 155, Theme::textPrimary);
                });
        }

        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"Y", Theme::btnY, uiText(state.config, "preview")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── GALLERY ───
    } else if (bg == Screen::Gallery) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "gallery"), Theme::textAccent);
        int total = (int)state.galleryImages.size();
        if (total == 0) {
            int emptyY = 140;
            for (const std::string& ln : wrapText(small, uiText(state.config, "gallery_empty"), mainPaneW - 160)) {
                drawTextRTL(renderer, small, ln, mainPaneX + 70, mainPaneX + mainPaneW - 90, emptyY, Theme::textMuted);
                emptyY += 22;
            }
        } else {
            drawImageGrid(renderer, small, mainPaneX, mainPaneW, total, state.galView,
                [&](int i) { return getOrLoadThumbnailFromPath(renderer, state.galleryImages[i].path); },
                [&](int i, int x, int y) {
                    bool gen = state.galleryImages[i].generated;
                    const char* badge = uiText(state.config, gen ? "gallery_generated" : "gallery_given");
                    SDL_Color badgeCol = gen ? Theme::accentPurple : Theme::accentCyan;
                    int bw = 0; measureText(small, badge, &bw, nullptr);
                    drawText(renderer, small, badge, x + 10 + (240 - bw) / 2, y + 155, badgeCol);
                });
        }
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "go_to_chat")},
            {"Y", Theme::btnY, uiText(state.config, "preview")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });
    }

    // Main pane dim overlay when sidebar is active
    if (state.chatFadeOpacity > 0.0f) {
        int dimW = width - mainPaneX;
        if (dimW > 0) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            Uint8 alpha = (Uint8)(120 * state.chatFadeOpacity);
            fillRect(renderer, mainPaneX, 0, dimW, Theme::screenH, SDL_Color{0, 0, 0, alpha});
        }
    }

    // ── Unified gliding selection highlight ──
    // One bright outline that slides to the focused element, INCLUDING across the
    // pane divider (menu list <-> sidebar). Drawn here, over both panes, so the
    // cross-pane glide isn't clipped. Grids keep their own (scroll-clipped) hover.
    drawUnifiedHover(renderer, state, bg, mainPaneX, mainPaneW);

    // ─── DIALOG: CONFIRM DELETE ───
    if (state.screen == Screen::ConversationMenu || state.screen == Screen::ConfirmDelete) {
        int dlgW = Layout::dlgW, dlgH = Layout::dlgH;
        if (!g_dialogTexture) {
            g_dialogTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, dlgW, dlgH);
        }
        if (g_dialogTexture) {
            SDL_SetRenderTarget(renderer, g_dialogTexture);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
            SDL_RenderClear(renderer);

            fillRoundedRect(renderer, 0, 0, dlgW, dlgH, Theme::borderR, Theme::bgCard);
            drawRoundedRect(renderer, 0, 0, dlgW, dlgH, Theme::borderR,
                            state.screen == Screen::ConfirmDelete ? Theme::error : Theme::accentCyan);

            drawText(renderer, font, uiText(state.config,
                     state.screen == Screen::ConfirmDelete ? "confirm_delete" : "edit_conversation"),
                     40, 40, Theme::textPrimary);
            if (state.conversationSelection < (int)state.conversations.size()) {
                drawTextEllipsized(renderer, small, state.conversations[state.conversationSelection].title,
                                   40, 90, dlgW - 80, Theme::accentCyan);
            }
            int btnW = 460;
            bool menu = state.screen == Screen::ConversationMenu;

            // Both choices: the SELECTED one gets the blue hover, the other stays
            // neutral. No per-button A/Y icons (they suggested fixed shortcuts) and
            // no red fill (it fought with the blue selection). A validates, B backs.
            bool sel1 = (state.deleteDialogSelection == 0);
            fillRoundedRect(renderer, 40, 135, btnW, 46, 6, sel1 ? Theme::bgHover : Theme::bgElevated);
            drawRoundedRect(renderer, 40, 135, btnW, 46, 6, sel1 ? Theme::accentCyan : Theme::accentMuted);
            {
                const char* l1 = uiText(state.config, menu ? "rename" : "yes_delete");
                int w1 = 0, h1 = 0; measureText(small, l1, &w1, &h1);
                drawText(renderer, small, l1, 40 + (btnW - w1) / 2, 158 - h1 / 2, sel1 ? Theme::textPrimary : Theme::textSecondary);
            }

            bool sel2 = (state.deleteDialogSelection == 1);
            fillRoundedRect(renderer, 40, 190, btnW, 46, 6, sel2 ? Theme::bgHover : Theme::bgElevated);
            drawRoundedRect(renderer, 40, 190, btnW, 46, 6, sel2 ? Theme::accentCyan : Theme::accentMuted);
            {
                const char* l2 = uiText(state.config, menu ? "delete" : "no_cancel");
                int w2 = 0, h2 = 0; measureText(small, l2, &w2, &h2);
                drawText(renderer, small, l2, 40 + (btnW - w2) / 2, 213 - h2 / 2, sel2 ? Theme::textPrimary : Theme::textSecondary);
            }

            // Footer: A validates the highlighted choice, B goes back.
            drawButtonIcon(renderer, small, "A", 165, 262, Theme::btnA);
            drawText(renderer, small, uiText(state.config, "validate"), 183, 254, Theme::textSecondary);
            drawButtonIcon(renderer, small, "B", 315, 262, Theme::btnB);
            drawText(renderer, small, uiText(state.config, "back"), 333, 254, Theme::textSecondary);

            SDL_SetRenderTarget(renderer, nullptr);
            SDL_SetTextureBlendMode(g_dialogTexture, SDL_BLENDMODE_BLEND);

            Uint8 textureAlpha = (Uint8)(255 * state.deleteDialogScale);
            SDL_SetTextureAlphaMod(g_dialogTexture, textureAlpha);

            int alpha = (int)(180 * state.deleteDialogScale);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            fillRect(renderer, 0, 0, width, Theme::screenH, SDL_Color{0, 0, 0, (Uint8)alpha});

            SDL_Rect dstRect{ (width - dlgW) / 2, (Theme::screenH - dlgH) / 2, dlgW, dlgH };
            SDL_RenderCopy(renderer, g_dialogTexture, nullptr, &dstRect);
        }
    }

    drawToast(renderer, fonts, state);
    SDL_RenderPresent(renderer);
}

// ---- Hit-tests (geometry shared with rendering) ----------------------------

int uiHitConversation(const AppState& state, int ty) {
    if (state.conversations.empty()) return -1;
    if (ty < Layout::convListY || ty >= Layout::convListY + Layout::convVisible * Layout::convRowH) return -1;
    int idx = convFirst(state) + (ty - Layout::convListY) / Layout::convRowH;
    return (idx >= 0 && idx < (int)state.conversations.size()) ? idx : -1;
}

int uiHitOption(int ty) {
    if (ty < Layout::optBaseY || ty >= Layout::optBaseY + Layout::optCount * Layout::optStep) return -1;
    int idx = (ty - Layout::optBaseY) / Layout::optStep;
    return (idx >= 0 && idx < Layout::optCount) ? idx : -1;
}

int uiHitModel(int ty) {
    // MODEL_COUNT + 1 rows: the trailing row is the "custom model" entry.
    if (ty < Layout::modBaseY || ty >= Layout::modBaseY + (MODEL_COUNT + 1) * Layout::modStep) return -1;
    int idx = (ty - Layout::modBaseY) / Layout::modStep;
    return (idx >= 0 && idx <= MODEL_COUNT) ? idx : -1;
}

int uiHitImageEngine(int ty) {
    // +1 for the trailing "custom driver" row.
    if (ty < Layout::modBaseY || ty >= Layout::modBaseY + (IMAGE_ENGINE_COUNT + 1) * Layout::modStep) return -1;
    int idx = (ty - Layout::modBaseY) / Layout::modStep;
    return (idx >= 0 && idx <= IMAGE_ENGINE_COUNT) ? idx : -1;
}

int uiHitLanguage(const AppState& state, int ty) {
    if (ty < Layout::langBaseY || ty >= Layout::langBaseY + Layout::langVisible * Layout::langStep) return -1;
    int idx = langFirst(state) + (ty - Layout::langBaseY) / Layout::langStep;
    return (idx >= 0 && idx < LANGUAGE_COUNT) ? idx : -1;
}

// Shared hit-test for the smooth image grids: which cell (if any) is under (tx,ty),
// accounting for the pixel scroll and the clipped viewport.
static int hitImageGrid(int mainPaneX, int mainPaneW, int total, const GridView& v, int tx, int ty) {
    using namespace Layout;
    if (total == 0) return -1;
    if (ty < gridTop || ty >= gridTop + gridViewH) return -1;   // outside the scroll viewport
    int baseX = gridBaseX(mainPaneX, mainPaneW);
    int sc = (int)(v.scroll + 0.5f);
    for (int i = 0; i < total; ++i) {
        int x = baseX + (i % 3) * (gridCardW + gridGapX);
        int y = gridTop + (i / 3) * gridRowH - sc;
        if (tx >= x && tx < x + gridCardW && ty >= y && ty < y + gridCardH) return i;
    }
    return -1;
}

int uiHitScreenshot(const AppState& state, int tx, int ty) {
    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    return hitImageGrid(mainPaneX, Theme::screenW - mainPaneX,
                        (int)state.screenshotEntries.size(), state.scrView, tx, ty);
}

int uiHitGallery(const AppState& state, int tx, int ty) {
    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    return hitImageGrid(mainPaneX, Theme::screenW - mainPaneX,
                        (int)state.galleryImages.size(), state.galView, tx, ty);
}

int uiHitChatImage(const AppState& state, const FontChain& font, int tx, int ty) {
    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    const int chatAreaTop = Theme::headerH;
    const int chatAreaH = Theme::screenH - Theme::headerH - Theme::inputH;
    if (tx < mainPaneX || tx >= Theme::screenW || ty < chatAreaTop || ty >= chatAreaTop + chatAreaH) return -1;

    const int chatPadX = 40;
    const int maxBubbleW = 680;
    int y = chatAreaTop + 20 - state.scrollOffset;
    for (int i = 0; i < (int)state.messages.size(); ++i) {
        const Message& m = state.messages[i];
        std::string label = (m.role == "user") ? uiText(state.config, "you")
                          : ((m.role == "error") ? uiText(state.config, "error_label")
                                                 : uiText(state.config, "assistant_label"));
        if (!m.timestamp.empty()) label += "  " + formatTimestamp(state.config, m.timestamp);
        int labelW = 0;
        measureText(font, label, &labelW, nullptr);
        std::vector<std::string> lines = wrapText(font, m.text, maxBubbleW - 36);
        int actualMaxW = labelW;
        for (const std::string& line : lines) {
            int lineW = 0;
            measureText(font, line, &lineW, nullptr);
            actualMaxW = std::max(actualMaxW, lineW);
        }
        int diw = 0, dih = 0;
        if (!m.imagePath.empty()) chatImageSize(m.imagePath, diw, dih);
        int minBubbleW = m.imagePath.empty() ? 120 : (diw + 36);
        int bubbleW = std::max(minBubbleW, actualMaxW + 36);
        int bubbleH = 32 + (int)lines.size() * 27;
        if (!m.imagePath.empty()) bubbleH += dih + 15;
        int x = (m.role == "user") ? Theme::screenW - bubbleW - chatPadX - 10 : mainPaneX + chatPadX;
        if (!m.imagePath.empty()) {
            SDL_Rect img{ x + 18, y + 32 + (int)lines.size() * 27 + 5, diw, dih };
            if (tx >= img.x && tx < img.x + img.w && ty >= img.y && ty < img.y + img.h) return i;
        }
        y += bubbleH + 15;
    }
    return -1;
}
