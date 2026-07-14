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
static int scrFirst(const AppState& s) {
    int total = (int)s.screenshotEntries.size();
    int totalRows = (total + 2) / 3;
    return std::max(0, std::min(s.screenshotFirstIndex, totalRows - 2));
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

static SDL_Rect fitRect(int srcW, int srcH, int dstX, int dstY, int dstW, int dstH) {
    if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) return SDL_Rect{dstX, dstY, 0, 0};
    float scale = std::min((float)dstW / (float)srcW, (float)dstH / (float)srcH);
    int w = std::max(1, (int)(srcW * scale));
    int h = std::max(1, (int)(srcH * scale));
    return SDL_Rect{dstX + (dstW - w) / 2, dstY + (dstH - h) / 2, w, h};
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

static void drawHeader(SDL_Renderer* r, const FontChain& font, int paneX, int paneW,
                       const std::string& title, SDL_Color titleColor) {
    fillRect(r, paneX, 0, paneW, Theme::headerH, Theme::bgDeep);
    fillRect(r, paneX, Theme::headerH - 1, paneW, 1, Theme::accentMuted);
    drawText(r, font, title, paneX + 40, 20, titleColor);
}

struct Hint { const char* btn; SDL_Color color; const char* label; };

// Unified control bar (replaces the 4 copy-pasted footers).
static void drawControlBar(SDL_Renderer* r, const FontChain& small, int paneX, int paneW,
                           const std::vector<Hint>& hints) {
    int footerY = Theme::screenH - Theme::inputH;
    fillRect(r, paneX, footerY, paneW, Theme::inputH, Theme::bgSidebar);
    fillRect(r, paneX, footerY, paneW, 1, Theme::accentMuted);
    int cy = footerY + Theme::inputH / 2;
    int x = paneX + 40;
    for (const Hint& h : hints) {
        drawButtonIcon(r, small, h.btn, x, cy, h.color);
        int tw = 0, th = 0;
        measureText(small, h.label, &tw, &th);
        drawText(r, small, h.label, x + 20, cy - th / 2 - 1, Theme::textPrimary);
        x += 20 + tw + 44;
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
    drawText(renderer, bodySmall, uiText(state.config, "selected_model_label"), 20 + sx, 80, Theme::textMuted);
    bool modelFocused = (state.sidebarActive && state.sidebarSelection == 0);
    fillRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8, Theme::bgCard);
    drawRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8,
                    modelFocused ? Theme::accentCyan : Theme::accentMuted);
    drawTextEllipsized(renderer, small, state.config.model, 30 + sx, Layout::modelBtnY + 14,
                       Theme::sidebarW - 75, Theme::textAccent);
    drawChevronDown(renderer, Theme::sidebarW - 30 + sx, Layout::modelBtnY + Layout::modelBtnH / 2, Theme::textSecondary);

    // Conversation list
    drawText(renderer, bodySmall, uiText(state.config, "conversations"), 20 + sx, 160, Theme::textMuted);
    if (state.conversations.empty()) {
        drawText(renderer, small, uiText(state.config, "none_saved"), 30 + sx, Layout::convListY + 10, Theme::textMuted);
    } else {
        int first = convFirst(state);
        for (int i = first; i < (int)state.conversations.size() && i < first + Layout::convVisible; ++i) {
            const Conversation& c = state.conversations[i];
            int rowY = Layout::convListY + (i - first) * Layout::convRowH;
            bool active  = (c.id == state.conversationId);
            bool focused = (state.sidebarActive && state.sidebarSelection == 1 && state.conversationSelection == i);

            SDL_Color itemBg = active ? Theme::bgElevated : (focused ? Theme::bgHover : Theme::bgSidebar);
            fillRoundedRect(renderer, 15 + sx, rowY, Theme::sidebarW - 30, Layout::convCardH, 6, itemBg);
            if (active)  fillRect(renderer, 15 + sx, rowY + 8, 3, 36, Theme::accentCyan);
            if (focused) drawRoundedRect(renderer, 15 + sx, rowY, Theme::sidebarW - 30, Layout::convCardH, 6, Theme::accentCyan);

            drawTextEllipsized(renderer, small, c.title, 30 + sx, rowY + 8, Theme::sidebarW - 55, Theme::textPrimary);
            drawText(renderer, bodySmall, c.updated, 30 + sx, rowY + 30, Theme::textMuted);
        }
        int convAreaH = Layout::convVisible * Layout::convRowH - 6;
        int totalConvH = (int)state.conversations.size() * Layout::convRowH;
        int scrollOffset = convFirst(state) * Layout::convRowH;
        drawScrollbar(renderer, Theme::sidebarW - 12 + sx, Layout::convListY, convAreaH, totalConvH, scrollOffset);
    }

    // Bottom action bar (top edge aligned with the main input bar)
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW, Theme::screenH - Layout::bottomBarY, Theme::bgSidebar);
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW - 1, 1, Theme::accentMuted);
    bool newBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 0);
    bool optBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 1);
    drawSwitchActionButton(renderer, small, "X", uiText(state.config, "new"),
                           15 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnX, newBtnFocused);
    drawSwitchActionButton(renderer, small, "+", uiText(state.config, "options"),
                           168 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnSystem, optBtnFocused);

    // Contextual "Y: edit" hint
    if (state.sidebarActive && state.sidebarSelection == 1 && !state.conversations.empty()) {
        int cyY = 604;
        drawButtonIcon(renderer, small, "Y", 35 + sx, cyY, Theme::btnY);
        int dh = 0; measureText(small, uiText(state.config, "edit"), nullptr, &dh);
        drawText(renderer, small, uiText(state.config, "edit"), 58 + sx, cyY - dh / 2 - 1, Theme::textPrimary);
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
                drawText(renderer, small, ln, qrX, ly, Theme::textSecondary);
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

        drawText(renderer, font, uiText(state.config, "pair_title"), rightColX, ty, Theme::textAccent);
        ty += 52;

        const char* stepKeys[] = { "pair_step1", "pair_step2", "pair_step3", "pair_step4" };
        for (int s = 0; s < 4; ++s) {
            SDL_Color col = (s == 2) ? Theme::accentCyan : Theme::textPrimary;  // highlight the "create token" step
            for (const std::string& ln : wrapText(small, uiText(state.config, stepKeys[s]), rightColW)) {
                drawText(renderer, small, ln, rightColX, ty, col);
                ty += 26;
            }
            ty += 14;  // gap between steps
        }

        int statusY = ty + 18;
        drawText(renderer, small, uiText(state.config, "pair_status"), rightColX, statusY, Theme::textSecondary);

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
        drawText(renderer, small, statusText, rightColX, statusY + 22, statusColor);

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
            SDL_RenderCopy(renderer, imgTex, nullptr, &dst);
        }
        drawControlBar(renderer, small, 0, Theme::screenW, {
            {"B", Theme::btnB, uiText(state.config, "back")},
        });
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
            for (int msgIndex = 0; msgIndex < (int)state.messages.size(); ++msgIndex) {
                const Message& m = state.messages[msgIndex];
                bool user    = m.role == "user";
                bool isError = m.role == "error";
                std::string label = user ? uiText(state.config, "you")
                                  : (isError ? uiText(state.config, "error_label")
                                             : uiText(state.config, "assistant_label"));
                if (!m.timestamp.empty()) label += "  " + m.timestamp;

                int lwLabel = 0;
                measureText(bodySmall, label.c_str(), &lwLabel, nullptr);
                std::vector<std::string> lines = wrapText(bodyFont, m.text, maxBubbleW - 36);
                int actualMaxW = lwLabel;
                for (const std::string& line : lines) {
                    int lw = 0; measureText(bodyFont, line.c_str(), &lw, nullptr);
                    if (lw > actualMaxW) actualMaxW = lw;
                }
                int minBubbleW = m.imagePath.empty() ? 120 : 336;
                int bubbleW = std::max(minBubbleW, actualMaxW + 36);
                int bubbleH = 32 + (int)lines.size() * 27;
                if (!m.imagePath.empty()) {
                    bubbleH += 169 + 15;
                }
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

                drawText(renderer, bodySmall, label, x + 18, by + 8, user ? Theme::textAccent : Theme::accentCyan, introA);
                int textY = by + 32;
                for (const std::string& line : lines) {
                    drawText(renderer, bodyFont, line, x + 18, textY, Theme::textPrimary, introA);
                    textY += 27;
                }
                if (!m.imagePath.empty()) {
                    SDL_Texture* imgTex = getOrLoadImageTexture(renderer, m.imagePath);
                    if (imgTex) {
                        SDL_Rect dstRect{ x + 18, textY + 5, 300, 169 };
                        SDL_SetTextureAlphaMod(imgTex, introA);
                        SDL_RenderCopy(renderer, imgTex, nullptr, &dstRect);
                        SDL_SetTextureAlphaMod(imgTex, 255);
                        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                        SDL_Color border = (state.selectedImageMessage == msgIndex) ? Theme::accentCyan : Theme::accentMuted;
                        border.a = introA;
                        SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);
                        SDL_RenderDrawRect(renderer, &dstRect);
                        if (state.selectedImageMessage == msgIndex) {
                            SDL_Rect outer{dstRect.x - 3, dstRect.y - 3, dstRect.w + 6, dstRect.h + 6};
                            SDL_RenderDrawRect(renderer, &outer);
                        }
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
        for (const auto& e : IMAGE_ENGINES) if (state.config.imageDriver == e.driver) engineName = e.label;

        // Label + right-aligned value (for settings) or chevron (for actions).
        struct Row { const char* label; std::string value; bool isAction; };
        Row rows[Layout::optCount] = {
            {uiText(state.config, "model"),       state.config.model, false},
            {uiText(state.config, "model_image"), engineName,         false},
            {uiText(state.config, "language"),    langName,           false},
            {uiText(state.config, "usage"),       "",                 true},
            {uiText(state.config, "token"),       "",                 true},
            {uiText(state.config, "quit"),        "",                 true},
        };
        for (int i = 0; i < Layout::optCount; ++i) {
            int yPos = Layout::optBaseY + i * Layout::optStep;
            bool touchFlashing = (state.touchFlashIndex == i && SDL_GetTicks() < state.touchFlashUntil);
            bool focused = (state.menuSelection == i && !state.sidebarActive);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::optCardH, 8,
                            (touchFlashing || focused) ? Theme::bgHover : Theme::bgCard);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::optCardH, 8,
                            (touchFlashing || focused) ? Theme::accentCyan : Theme::accentMuted);
            drawText(renderer, font, rows[i].label, mainPaneX + 68, yPos + Layout::optCardH / 2 - 13, Theme::textPrimary);
            if (rows[i].isAction) {
                drawChevronRight(renderer, width - 80, yPos + Layout::optCardH / 2, Theme::textMuted);
            } else {
                int vw = 0; measureText(bodySmall, rows[i].value.c_str(), &vw, nullptr);
                int maxVW = mainPaneW - 300;
                if (vw > maxVW) vw = maxVW;
                drawTextEllipsized(renderer, bodySmall, rows[i].value, width - 60 - vw,
                                   yPos + Layout::optCardH / 2 - 9, maxVW, Theme::textAccent);
            }
        }
        
        // Version and developer signature centered at the bottom
        int vw = 0, vh = 0;
        std::string versionStr = "ChatNX v1.0.0";
        measureText(small, versionStr, &vw, &vh);
        drawText(renderer, small, versionStr, mainPaneX + (mainPaneW - vw) / 2, 545, Theme::textMuted);

        int aw = 0, ah = 0;
        std::string authorStr = "by Jonathan8520";
        measureText(small, authorStr, &aw, &ah);
        drawText(renderer, small, authorStr, mainPaneX + (mainPaneW - aw) / 2, 545 + vh + 6, Theme::textMuted);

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
            bool focused = (state.modelSelection == i && !state.sidebarActive);
            SDL_Color itemBg = focused ? Theme::bgHover : (activeModel ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6,
                            activeModel ? Theme::accentCyan : Theme::accentMuted);
            const char* label = customRow
                ? (customModel && !state.config.model.empty() ? state.config.model.c_str() : "Custom model...")
                : MODELS[i];
            drawText(renderer, font, label, mainPaneX + 70, yPos + 12, Theme::textPrimary);
            // Cost badge ($/$$/$$$, coloured green/orange/red) for the built-in
            // models, so the quota cost of each choice is visible at a glance.
            if (!customRow) {
                int tier = MODEL_TIER[i];
                const char* badge = tier == 2 ? "$$$" : (tier == 1 ? "$$" : "$");
                SDL_Color tc = tier == 2 ? Theme::error : (tier == 1 ? Theme::warning : Theme::success);
                int bw = 0; measureText(small, badge, &bw, nullptr);
                drawText(renderer, small, badge, width - 70 - bw, yPos + 16, tc);
            }
            if (activeModel) drawText(renderer, small, uiText(state.config, "active_label"), width - 200, yPos + 16, Theme::success);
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
        for (int i = 0; i < IMAGE_ENGINE_COUNT; ++i) if (state.config.imageDriver == IMAGE_ENGINES[i].driver) customDriver = false;
        for (int i = 0; i <= IMAGE_ENGINE_COUNT; ++i) {
            bool customRow = (i == IMAGE_ENGINE_COUNT);
            int yPos = Layout::modBaseY + i * Layout::modStep;
            bool active = customRow ? customDriver : (state.config.imageDriver == IMAGE_ENGINES[i].driver);
            bool focused = (state.imageEngineSelection == i && !state.sidebarActive);
            SDL_Color itemBg = focused ? Theme::bgHover : (active ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6,
                            active ? Theme::accentCyan : Theme::accentMuted);
            const char* label = customRow
                ? (customDriver && !state.config.imageDriver.empty() ? state.config.imageDriver.c_str() : "Custom driver...")
                : IMAGE_ENGINES[i].label;
            drawText(renderer, font, label, mainPaneX + 70, yPos + 12, Theme::textPrimary);
            if (!customRow) {
                int tier = IMAGE_TIER[i];
                const char* badge = tier == 2 ? "$$$" : (tier == 1 ? "$$" : "$");
                SDL_Color tc = tier == 2 ? Theme::error : (tier == 1 ? Theme::warning : Theme::success);
                int bw = 0; measureText(small, badge, &bw, nullptr);
                drawText(renderer, small, badge, width - 70 - bw, yPos + 16, tc);
            }
            if (active) drawText(renderer, small, uiText(state.config, "active_label"), width - 200, yPos + 16, Theme::success);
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
            bool focused = (state.languageSelection == i && !state.sidebarActive);
            SDL_Color itemBg = focused ? Theme::bgHover : (activeLang ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::langRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::langRowH, 6,
                            activeLang ? Theme::accentCyan : Theme::accentMuted);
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
        // list below it scrolls (usageScroll never offsets this card).
        int cardY = 92, cardH = 146;
        fillRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, cardH, Theme::borderR, Theme::accentMuted);

        if (qBusy) {
            drawText(renderer, font, uiText(state.config, "loading_quota"), mainPaneX + 70, cardY + 58, Theme::warning);
        } else if (qLoaded) {
            double used = qAllow - qRemain;
            double percent = qAllow > 0 ? used * 100.0 / qAllow : 0;
            char line[160];
            snprintf(line, sizeof(line), "%s : %.1f %%", uiText(state.config, "usage_quota"), percent);
            drawText(renderer, font, line, mainPaneX + 70, cardY + 26, Theme::textPrimary);
            snprintf(line, sizeof(line), "%s : %.2f / %.2f USD", uiText(state.config, "remaining"),
                     qRemain / 100000000.0, qAllow / 100000000.0);
            drawText(renderer, small, line, mainPaneX + 70, cardY + 72, Theme::success);

            int barW = mainPaneW - 140;
            fillRoundedRect(renderer, mainPaneX + 70, cardY + 108, barW, 16, 8, Theme::bgDeep);
            int fillW = (int)(barW * std::min(1.0, qAllow > 0 ? used / qAllow : 0));
            if (fillW > 0) fillRoundedRect(renderer, mainPaneX + 70, cardY + 108, fillW, 16, 8, Theme::accentCyan);
        } else {
            std::string qErr = netErrorText(state.config, qErrCode, qErrDetail);
            drawText(renderer, font, qErr, mainPaneX + 70, cardY + 58, Theme::error);
        }

        // Per-resource breakdown (scrollable, sorted by cost) — mirrors Puter's
        // dashboard "Usage Details" table. Data comes free with the quota fetch.
        int headingY   = cardY + cardH + 18;
        drawText(renderer, font, uiText(state.config, "usage_details"), mainPaneX + 40, headingY, Theme::textAccent);

        int listTop    = headingY + 40;
        int listBottom = Theme::screenH - 72;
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

                    double usd = e.cost / 100000000.0;
                    char c[32];
                    if (usd >= 0.01) snprintf(c, sizeof(c), "$%.2f", usd);
                    else             snprintf(c, sizeof(c), "$%.4f", usd);
                    int cw = 0; measureText(small, c, &cw, nullptr);
                    drawText(renderer, small, c, costX - cw, ry + 6, usd >= 0.01 ? Theme::warning : Theme::textMuted);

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
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── SCREENSHOTS ───
    } else if (bg == Screen::Screenshots) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "capture_title"), Theme::textAccent);
        int totalScr = (int)state.screenshotEntries.size();
        if (state.screenshotEntries.empty()) {
            drawText(renderer, font, uiText(state.config, "none_saved"), mainPaneX + 70, Layout::scrBaseY + 20, Theme::textMuted);
        } else {
            int cardW = 260, cardH = 190;
            int gapX = 35, gapY = 30;
            int baseY = 120;
            int gridW = 3 * cardW + 2 * gapX;
            int baseX = mainPaneX + (mainPaneW - gridW) / 2;

            int firstRow = scrFirst(state);
            for (int r = 0; r < 2; ++r) {
                for (int c = 0; c < 3; ++c) {
                    int idx = (firstRow + r) * 3 + c;
                    if (idx >= totalScr) break;
                    int x = baseX + c * (cardW + gapX);
                    int y = baseY + r * (cardH + gapY);

                    bool focused = (state.screenshotSelection == idx && !state.sidebarActive);
                    SDL_Color itemBg = focused ? Theme::bgHover : Theme::bgCard;

                    fillRoundedRect(renderer, x, y, cardW, cardH, 8, itemBg);
                    drawRoundedRect(renderer, x, y, cardW, cardH, 8,
                                    focused ? Theme::accentCyan : Theme::accentMuted);

                    SDL_Texture* thumbTex = getOrLoadScreenshotThumbnail(renderer, state.screenshotEntries[idx]);
                    if (thumbTex) {
                        SDL_Rect thumbRect{ x + 10, y + 10, 240, 135 };
                        SDL_RenderCopy(renderer, thumbTex, nullptr, &thumbRect);
                        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                        SDL_SetRenderDrawColor(renderer, Theme::accentMuted.r, Theme::accentMuted.g, Theme::accentMuted.b, Theme::accentMuted.a);
                        SDL_RenderDrawRect(renderer, &thumbRect);
                    } else {
                        fillRect(renderer, x + 10, y + 10, 240, 135, Theme::bgDeep);
                        int placeholderW = 0, placeholderH = 0;
                        measureText(small, "N/A", &placeholderW, &placeholderH);
                        drawText(renderer, small, "N/A", x + 10 + (240 - placeholderW)/2, y + 10 + (135 - placeholderH)/2, Theme::textMuted);
                    }

                    int tw = 0, th = 0;
                    measureText(small, state.screenshotEntries[idx].label.c_str(), &tw, &th);
                    drawText(renderer, small, state.screenshotEntries[idx].label, x + 10 + (240 - tw) / 2, y + 155, Theme::textPrimary);
                }
            }
            int totalRows = (totalScr + 2) / 3;
            drawScrollbar(renderer, width - 12, baseY, 410,
                          totalRows * 220, firstRow * 220);
        }

        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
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

int uiHitScreenshot(const AppState& state, int tx, int ty) {
    int total = (int)state.screenshotEntries.size();
    if (total == 0) return -1;

    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    const int mainPaneW = Theme::screenW - mainPaneX;
    
    int cardW = 260, cardH = 190;
    int gapX = 35, gapY = 30;
    int baseY = 120;
    int gridW = 3 * cardW + 2 * gapX;
    int baseX = mainPaneX + (mainPaneW - gridW) / 2;

    int firstRow = scrFirst(state);
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 3; ++c) {
            int idx = (firstRow + r) * 3 + c;
            if (idx >= total) break;
            int x = baseX + c * (cardW + gapX);
            int y = baseY + r * (cardH + gapY);
            if (tx >= x && tx < x + cardW && ty >= y && ty < y + cardH) {
                return idx;
            }
        }
    }
    return -1;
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
        if (!m.timestamp.empty()) label += "  " + m.timestamp;
        int labelW = 0;
        measureText(font, label, &labelW, nullptr);
        std::vector<std::string> lines = wrapText(font, m.text, maxBubbleW - 36);
        int actualMaxW = labelW;
        for (const std::string& line : lines) {
            int lineW = 0;
            measureText(font, line, &lineW, nullptr);
            actualMaxW = std::max(actualMaxW, lineW);
        }
        int minBubbleW = m.imagePath.empty() ? 120 : 336;
        int bubbleW = std::max(minBubbleW, actualMaxW + 36);
        int bubbleH = 32 + (int)lines.size() * 27;
        if (!m.imagePath.empty()) bubbleH += 169 + 15;
        int x = (m.role == "user") ? Theme::screenW - bubbleW - chatPadX - 10 : mainPaneX + chatPadX;
        if (!m.imagePath.empty()) {
            SDL_Rect img{ x + 18, y + 32 + (int)lines.size() * 27 + 5, 300, 169 };
            if (tx >= img.x && tx < img.x + img.w && ty >= img.y && ty < img.y + img.h) return i;
        }
        y += bubbleH + 15;
    }
    return -1;
}
