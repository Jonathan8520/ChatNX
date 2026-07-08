#include "ui.h"
#include "constants.h"
#include "gfx.h"
#include "i18n.h"
#include "theme.h"

#include <algorithm>
#include <cstdio>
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

// Down chevron drawn with strokes (no dependency on a font glyph).
static void drawChevronDown(SDL_Renderer* r, int cx, int cy, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLine(r, cx - 5, cy - 2, cx, cy + 3);
    SDL_RenderDrawLine(r, cx, cy + 3, cx + 5, cy - 2);
    SDL_RenderDrawLine(r, cx - 5, cy - 1, cx, cy + 4);
    SDL_RenderDrawLine(r, cx, cy + 4, cx + 5, cy - 1);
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

    fillRoundedRect(renderer, 15 + sx, 12, 40, 40, 8, Theme::accentCyan);
    drawText(renderer, font, "NX", 22 + sx, 19, Theme::bgDeep);
    drawText(renderer, font, "ChatNX", 68 + sx, 18, Theme::textPrimary);

    // Model selector
    drawText(renderer, bodySmall, uiText(state.config, "selected_model_label"), 20 + sx, 68, Theme::textMuted);
    bool modelFocused = (state.sidebarActive && state.sidebarSelection == 0);
    fillRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8, Theme::bgCard);
    drawRoundedRect(renderer, 15 + sx, Layout::modelBtnY, Theme::sidebarW - 30, Layout::modelBtnH, 8,
                    modelFocused ? Theme::accentCyan : Theme::accentMuted);
    drawTextEllipsized(renderer, small, state.config.model, 30 + sx, Layout::modelBtnY + 14,
                       Theme::sidebarW - 75, Theme::textAccent);
    drawChevronDown(renderer, Theme::sidebarW - 30 + sx, Layout::modelBtnY + Layout::modelBtnH / 2, Theme::textSecondary);

    // Conversation list
    drawText(renderer, bodySmall, uiText(state.config, "conversations"), 20 + sx, 152, Theme::textMuted);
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
    }

    // Bottom action bar
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW, 90, Theme::bgSidebar);
    fillRect(renderer, sx, Layout::bottomBarY, Theme::sidebarW - 1, 1, Theme::accentMuted);
    bool newBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 0);
    bool optBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 1);
    drawSwitchActionButton(renderer, small, "X", uiText(state.config, "new"),
                           15 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnX, newBtnFocused);
    drawSwitchActionButton(renderer, small, "+", uiText(state.config, "options"),
                           168 + sx, Layout::bottomBtnY, Layout::bottomBtnW, Layout::bottomBtnH, Theme::btnSystem, optBtnFocused);

    // Contextual "L: delete" hint
    if (state.sidebarActive && state.sidebarSelection == 1 && !state.conversations.empty()) {
        int cyL = 604;
        drawShoulderButtonIcon(renderer, small, "L", 35 + sx, cyL, Theme::btnSystem);
        int dh = 0; measureText(small, uiText(state.config, "delete"), nullptr, &dh);
        drawText(renderer, small, uiText(state.config, "delete"), 58 + sx, cyL - dh / 2 - 1, Theme::textPrimary);
    }

    // ==========================================================
    //  2. MAIN PANEL
    // ==========================================================

    // Initial configuration required
    if (state.config.token.empty()) {
        fillRoundedRect(renderer, mainPaneX + 40, 40, mainPaneW - 80, 640, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, 40, mainPaneW - 80, 640, Theme::borderR, Theme::accentMuted);
        drawText(renderer, font, uiText(state.config, "config_required"), mainPaneX + 80, 80, Theme::textAccent);

        if (qrTexture) {
            SDL_Rect qrDst{mainPaneX + 80, 150, 260, 260};
            SDL_RenderCopy(renderer, qrTexture, nullptr, &qrDst);
        }
        drawText(renderer, small, uiText(state.config, "scan_qr"), mainPaneX + 80, 430, Theme::textMuted);
        drawText(renderer, small, "puter.com/dashboard", mainPaneX + 80, 455, Theme::accentCyan);

        int listX = mainPaneX + 380;
        drawText(renderer, font, uiText(state.config, "step1"), listX, 160, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step2"), listX, 215, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step3"), listX, 270, Theme::textPrimary);

        int btnY = 360;
        fillRoundedRect(renderer, listX, btnY, 400, 46, 8, Theme::bgElevated);
        drawButtonIcon(renderer, small, "Y", listX + 25, btnY + 23, Theme::btnY);
        int eh = 0; measureText(small, uiText(state.config, "enter_token"), nullptr, &eh);
        drawText(renderer, small, uiText(state.config, "enter_token"), listX + 55, btnY + 23 - eh / 2 - 1, Theme::textPrimary);

        fillRoundedRect(renderer, listX, btnY + 60, 400, 46, 8, Theme::bgElevated);
        drawButtonIcon(renderer, small, "A", listX + 25, btnY + 83, Theme::btnA);
        int rh = 0; measureText(small, uiText(state.config, "reload_config"), nullptr, &rh);
        drawText(renderer, small, uiText(state.config, "reload_config"), listX + 55, btnY + 83 - rh / 2 - 1, Theme::textPrimary);

        drawText(renderer, small, uiText(state.config, "token_hidden"), mainPaneX + 80, 620, Theme::textMuted);
        SDL_RenderPresent(renderer);
        return;
    }

    // ─── CHAT ───
    if (state.screen == Screen::Chat) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, state.conversationTitle, Theme::textPrimary);
        if (state.busy.load()) {
            int th = 0; measureText(small, uiText(state.config, "thinking"), nullptr, &th);
            drawText(renderer, small, uiText(state.config, "thinking"), width - 190, Theme::headerH / 2 - th / 2, Theme::warning);
        } else if (state.sttBusy.load()) {
            int th = 0; measureText(small, uiText(state.config, "mic_transcribing"), nullptr, &th);
            drawText(renderer, small, uiText(state.config, "mic_transcribing"), width - 230, Theme::headerH / 2 - th / 2, Theme::accentCyan);
        }

        SDL_Rect clip{mainPaneX, chatAreaTop, mainPaneW, chatAreaH};
        SDL_RenderSetClipRect(renderer, &clip);

        const int chatPadX = 40;
        const int maxBubbleW = 680;
        int totalHeight = 26;
        for (const Message& m : state.messages) totalHeight += messageHeight(bodyFont, m, maxBubbleW);

        int maxScroll = std::max(0, totalHeight - chatAreaH + 20);
        state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));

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
            for (const Message& m : state.messages) {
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
                int bubbleW = std::max(120, actualMaxW + 36);
                int bubbleH = 32 + (int)lines.size() * 27;
                int x = user ? width - bubbleW - chatPadX - 10 : mainPaneX + chatPadX;
                SDL_Color bg = user ? Theme::bubbleUser : (isError ? Theme::errorBg : Theme::bubbleAssist);

                fillRoundedRect(renderer, x, y, bubbleW, bubbleH, Theme::borderR, bg);
                if (!user && !isError) drawRoundedRect(renderer, x, y, bubbleW, bubbleH, Theme::borderR, Theme::accentMuted);

                drawText(renderer, bodySmall, label, x + 18, y + 8, user ? Theme::textAccent : Theme::accentCyan);
                int textY = y + 32;
                for (const std::string& line : lines) {
                    drawText(renderer, bodyFont, line, x + 18, textY, Theme::textPrimary);
                    textY += 27;
                }
                y += bubbleH + 15;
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

            // Elapsed time (e.g. "3s")
            char elapsedStr[16];
            snprintf(elapsedStr, sizeof(elapsedStr), "%us", elapsed / 1000);
            int tw = 0; measureText(small, elapsedStr, &tw, nullptr);
            drawText(renderer, small, elapsedStr, width - tw - 50, dotCy - 9, Theme::textMuted);
        } else {
            fillRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::bgDeep);
            drawRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::accentMuted);
            int cy = sendY + 40;
            drawButtonIcon(renderer, small, "A", mainPaneX + 55, cy, Theme::btnA);
            drawText(renderer, small, uiText(state.config, "start"), mainPaneX + 85, cy - 9, Theme::textSecondary);

            // "R: Mic" hint (only if microphone is available)
            if (state.micAvailable && !state.busy.load() && !state.sttBusy.load()) {
                const char* micHint = uiText(state.config, "mic_hold");
                int mw = 0; measureText(small, micHint, &mw, nullptr);
                drawShoulderButtonIcon(renderer, small, "R", width - mw - 70, cy, Theme::btnSystem);
                drawText(renderer, small, micHint, width - mw - 45, cy - 9, Theme::textMuted);
            } else {
                // Subtle "- List" reminder on the right of the pad.
                const char* listHint = uiText(state.config, "list");
                int lh = 0; measureText(small, listHint, &lh, nullptr);
                drawText(renderer, small, listHint, width - lh - 45, cy - 9, Theme::textMuted);
            }
        }

    // ─── OPTIONS ───
    } else if (state.screen == Screen::Options) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "options"), Theme::textAccent);

        std::string langName = state.config.language;
        for (const auto& l : LANGUAGES) if (state.config.language == l.code) langName = l.name;

        // Label + right-aligned value (for settings) or chevron (for actions).
        struct Row { const char* label; std::string value; bool isAction; };
        Row rows[Layout::optCount] = {
            {uiText(state.config, "model"),    state.config.model, false},
            {uiText(state.config, "language"), langName,           false},
            {uiText(state.config, "usage"),    "",                 true},
            {uiText(state.config, "token"),    "",                 true},
            {uiText(state.config, "analyze"),  "",                 true},
            {uiText(state.config, "quit"),     "",                 true},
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
                drawChevronDown(renderer, width - 80, yPos + Layout::optCardH / 2, Theme::textMuted);
            } else {
                int vw = 0; measureText(bodySmall, rows[i].value.c_str(), &vw, nullptr);
                int maxVW = mainPaneW - 300;
                if (vw > maxVW) vw = maxVW;
                drawTextEllipsized(renderer, bodySmall, rows[i].value, width - 60 - vw,
                                   yPos + Layout::optCardH / 2 - 9, maxVW, Theme::textAccent);
            }
        }
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "validate")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── MODELS ───
    } else if (state.screen == Screen::Models) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "choose_model"), Theme::textAccent);
        for (int i = 0; i < MODEL_COUNT; ++i) {
            int yPos = Layout::modBaseY + i * Layout::modStep;
            bool activeModel = (state.config.model == MODELS[i]);
            bool focused = (state.modelSelection == i && !state.sidebarActive);
            SDL_Color itemBg = focused ? Theme::bgHover : (activeModel ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, Layout::modRowH, 6,
                            activeModel ? Theme::accentCyan : Theme::accentMuted);
            drawText(renderer, font, MODELS[i], mainPaneX + 70, yPos + 12, Theme::textPrimary);
            if (activeModel) drawText(renderer, small, uiText(state.config, "active_label"), width - 120, yPos + 16, Theme::success);
        }
        drawText(renderer, small, uiText(state.config, "model_note"), mainPaneX + 40, 600, Theme::textMuted);
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "choose")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });

    // ─── LANGUAGES ───
    } else if (state.screen == Screen::Languages) {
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
    } else if (state.screen == Screen::Usage) {
        drawHeader(renderer, font, mainPaneX, mainPaneW, uiText(state.config, "usage_title"), Theme::textAccent);
        int cardY = 120;
        fillRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, 420, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, 420, Theme::borderR, Theme::accentMuted);

        if (state.quotaBusy.load()) {
            drawText(renderer, font, uiText(state.config, "loading_quota"), mainPaneX + 80, cardY + 50, Theme::warning);
        } else if (state.quotaLoaded) {
            double used = state.quotaAllowance - state.quotaRemaining;
            double percent = state.quotaAllowance > 0 ? used * 100.0 / state.quotaAllowance : 0;
            char line[160];
            snprintf(line, sizeof(line), "%s : %.1f %%", uiText(state.config, "usage_quota"), percent);
            drawText(renderer, font, line, mainPaneX + 80, cardY + 50, Theme::textPrimary);
            snprintf(line, sizeof(line), "%s : %.2f / %.2f USD", uiText(state.config, "remaining"),
                     state.quotaRemaining / 100000000.0, state.quotaAllowance / 100000000.0);
            drawText(renderer, font, line, mainPaneX + 80, cardY + 110, Theme::success);

            int barW = mainPaneW - 240;
            fillRoundedRect(renderer, mainPaneX + 80, cardY + 180, barW, 24, 12, Theme::bgDeep);
            int fillW = (int)(barW * std::min(1.0, state.quotaAllowance > 0 ? used / state.quotaAllowance : 0));
            if (fillW > 0) fillRoundedRect(renderer, mainPaneX + 80, cardY + 180, fillW, 24, 12, Theme::accentCyan);

            char stats[256];
            snprintf(stats, sizeof(stats), "%s : %lu", uiText(state.config, "requests"), state.requestCount);
            drawText(renderer, small, stats, mainPaneX + 80, cardY + 250, Theme::textSecondary);
            snprintf(stats, sizeof(stats), "%s : %lu", uiText(state.config, "tokens_est"), state.estimatedTokens);
            drawText(renderer, small, stats, mainPaneX + 80, cardY + 290, Theme::textSecondary);
        } else {
            drawText(renderer, font, state.quotaError, mainPaneX + 80, cardY + 50, Theme::error);
        }
        drawText(renderer, small, uiText(state.config, "usage_info"), mainPaneX + 80, cardY + 360, Theme::textMuted);
        drawControlBar(renderer, small, mainPaneX, mainPaneW, {
            {"A", Theme::btnA, uiText(state.config, "refresh")},
            {"B", Theme::btnB, uiText(state.config, "back")},
        });
    }

    // ─── DIALOG: CONFIRM DELETE ───
    if (state.screen == Screen::ConfirmDelete) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, Theme::screenH, SDL_Color{0, 0, 0, 180});

        int dlgW = Layout::dlgW, dlgH = Layout::dlgH;
        int dlgX = (width - dlgW) / 2;
        int dlgY = (Theme::screenH - dlgH) / 2;
        fillRoundedRect(renderer, dlgX, dlgY, dlgW, dlgH, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, dlgX, dlgY, dlgW, dlgH, Theme::borderR, Theme::error);

        drawText(renderer, font, uiText(state.config, "confirm_delete"), dlgX + 40, dlgY + 40, Theme::textPrimary);
        if (state.conversationSelection < (int)state.conversations.size()) {
            drawTextEllipsized(renderer, small, state.conversations[state.conversationSelection].title,
                               dlgX + 40, dlgY + 90, dlgW - 80, Theme::accentCyan);
        }
        int btnW = 460;
        fillRoundedRect(renderer, dlgX + 40, dlgY + 135, btnW, 46, 6, Theme::errorBg);
        drawRoundedRect(renderer, dlgX + 40, dlgY + 135, btnW, 46, 6, Theme::error);
        drawButtonIcon(renderer, small, "A", dlgX + 65, dlgY + 158, Theme::btnA);
        int dw = 0; measureText(small, uiText(state.config, "yes_delete"), nullptr, &dw);
        drawText(renderer, small, uiText(state.config, "yes_delete"), dlgX + 95, dlgY + 158 - dw / 2 - 1, Theme::textPrimary);

        fillRoundedRect(renderer, dlgX + 40, dlgY + 190, btnW, 46, 6, Theme::bgElevated);
        drawRoundedRect(renderer, dlgX + 40, dlgY + 190, btnW, 46, 6, Theme::accentMuted);
        drawButtonIcon(renderer, small, "B", dlgX + 65, dlgY + 213, Theme::btnB);
        int cw = 0; measureText(small, uiText(state.config, "no_cancel"), nullptr, &cw);
        drawText(renderer, small, uiText(state.config, "no_cancel"), dlgX + 95, dlgY + 213 - cw / 2 - 1, Theme::textPrimary);
    }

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
    if (ty < Layout::modBaseY || ty >= Layout::modBaseY + MODEL_COUNT * Layout::modStep) return -1;
    int idx = (ty - Layout::modBaseY) / Layout::modStep;
    return (idx >= 0 && idx < MODEL_COUNT) ? idx : -1;
}

int uiHitLanguage(const AppState& state, int ty) {
    if (ty < Layout::langBaseY || ty >= Layout::langBaseY + Layout::langVisible * Layout::langStep) return -1;
    int idx = langFirst(state) + (ty - Layout::langBaseY) / Layout::langStep;
    return (idx >= 0 && idx < LANGUAGE_COUNT) ? idx : -1;
}
