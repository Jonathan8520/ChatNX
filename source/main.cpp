#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "album.h"
#include "audio.h"
#include "gfx.h"
#include "constants.h"
#include "i18n.h"
#include "keyboard.h"
#include "net.h"
#include "stt.h"
#include "store.h"
#include "theme.h"
#include "types.h"
#include "ui.h"
#include "util.h"

// ============================================================================
//  MAIN LOOP — initialization, input (pad + touch), rendering.
// ============================================================================

static bool repeatNavigation(AppState& state, u64 down, u64 held, u64 mask, int direction) {
    Uint32 now = SDL_GetTicks();
    if (down & mask) {
        state.repeatDirection = direction;
        state.repeatAt = now + 360;
        return true;
    }
    if ((held & mask) && state.repeatDirection == direction && now >= state.repeatAt) {
        state.repeatAt = now + 90;
        return true;
    }
    return false;
}

int main(int, char**) {
    socketInitializeDefault();
    nxlinkStdio();
    fsdevMountSdmc();
    curl_global_init(CURL_GLOBAL_DEFAULT);
    Result romfsRc = romfsInit();

    migrateLegacyConfig();

    bool configCreated = false;
    AppState state;
    state.config = loadConfig(configCreated);
    state.conversations = loadConversations();
    state.conversationId = newId();
    state.conversationTitle = uiText(state.config, "new_conversation");
    state.conversationCreated = nowText();

    for (const Conversation& c : state.conversations)
        for (const Message& m : c.messages) {
            state.estimatedTokens += (unsigned long)(m.text.size() / 4 + 1);
            if (m.role == "assistant") ++state.requestCount;
        }

    state.status = state.config.token.empty()
        ? uiText(state.config, "token_missing")
        : std::string("A: ") + uiText(state.config, "write") + "  |  " + state.config.model;

    printf("[CFG] %s, model=%s, token=%s\n", CONFIG_PATH, state.config.model.c_str(),
           state.config.token.empty() ? "absent" : "present");

    Result plRc = plInitialize(PlServiceType_User);
    if (R_FAILED(plRc)) { printf("[FONT] plInitialize: 0x%08x\n", plRc); return 1; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0 || TTF_Init() != 0) {
        printf("[SDL] Init: %s / %s\n", SDL_GetError(), TTF_GetError());
        plExit();
        return 1;
    }

    // Audio input (USB headset microphone)
    audioInit();
    state.micAvailable = audioHasDevice();

    SDL_Window* window = SDL_CreateWindow("ChatNX", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          Theme::screenW, Theme::screenH, SDL_WINDOW_FULLSCREEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    // Build the font chains. Each Nintendo shared font is opened at both sizes
    // and appended in fallback priority order; per-glyph fallback (gfx.cpp) then
    // picks the first font that provides each character. GNU Unifont is the last
    // resort for scripts the Switch doesn't ship (Thai, Arabic, Hebrew, …).
    Fonts fonts;
    auto addSharedFont = [&](PlSharedFontType type) {
        PlFontData fd{};
        if (R_FAILED(plGetSharedFontByType(&fd, type))) return;
        if (TTF_Font* b = TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, (int)fd.size), 1, 22))
            fonts.body.fonts.push_back(b);
        if (TTF_Font* s = TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, (int)fd.size), 1, 16))
            fonts.small.fonts.push_back(s);
    };
    auto addRomfsFont = [&](const char* path) {
        if (R_FAILED(romfsRc)) return;
        if (TTF_Font* b = TTF_OpenFont(path, 22)) fonts.body.fonts.push_back(b);
        if (TTF_Font* s = TTF_OpenFont(path, 16)) fonts.small.fonts.push_back(s);
    };
    addSharedFont(PlSharedFontType_Standard);              // Latin + Japanese (primary)
    addSharedFont(PlSharedFontType_ChineseSimplified);
    addSharedFont(PlSharedFontType_ExtChineseSimplified);
    addSharedFont(PlSharedFontType_ChineseTraditional);
    addSharedFont(PlSharedFontType_KO);                    // Korean
    // Noto fills the scripts the Switch doesn't ship, with real typographic
    // quality (HarfBuzz handles Thai/Devanagari shaping; Arabic/Hebrew glyphs are
    // correct here too, right-to-left reordering is handled in gfx.cpp).
    // NotoSans also covers the Latin gaps the Nintendo font lacks (Vietnamese
    // precomposed vowels, Greek); it replaces the far heavier GNU Unifont.
    addRomfsFont("romfs:/NotoSans.ttf");
    addRomfsFont("romfs:/NotoSansArabic.ttf");
    addRomfsFont("romfs:/NotoSansHebrew.ttf");
    addRomfsFont("romfs:/NotoSansThai.ttf");
    addRomfsFont("romfs:/NotoSansDevanagari.ttf");

    SDL_Texture* qrTexture = nullptr;
    if (R_SUCCEEDED(romfsRc)) {
        SDL_Surface* qrSurface = SDL_LoadBMP("romfs:/puter_dashboard_qr.bmp");
        if (qrSurface) { qrTexture = SDL_CreateTextureFromSurface(renderer, qrSurface); SDL_FreeSurface(qrSurface); }
    }

    if (!window || !renderer || !fonts.body.primary() || !fonts.small.primary()) {
        printf("[SDL] UI creation: %s / %s\n", SDL_GetError(), TTF_GetError());
        return 1;
    }

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    bool running = true;
    while (running && appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);
        SDL_Event event;

        // Detect a hot-plugged USB mic, but ONLY while none is known yet. Once a
        // device is found we stop polling: listing inputs while the capture
        // device is open is unreliable and can spuriously report "no device"
        // (which would wrongly hide the R hint after the first dictation).
        if (!state.micAvailable && !state.recording && !state.sttBusy.load()
                && SDL_GetTicks() >= state.micCheckAt) {
            state.micAvailable = audioHasDevice();
            state.micCheckAt   = SDL_GetTicks() + 1500;
        }

        const int sidebarRight = Theme::sidebarW + state.sidebarOffset;
        const int mainPaneX = sidebarRight;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_FINGERDOWN) {
                int tx = (int)(event.tfinger.x * Theme::screenW);
                int ty = (int)(event.tfinger.y * Theme::screenH);
                state.touchActive = true;
                state.lastTouchY = event.tfinger.y;

                if (tx < sidebarRight) {
                    // ── Sidebar (always visible) ──
                    if (state.config.token.empty()) {
                        // no action while the token is missing
                    } else if (ty >= Layout::modelBtnY && ty < Layout::modelBtnY + Layout::modelBtnH) {
                        if (state.sidebarActive && state.sidebarSelection == 0) {
                            state.screen = Screen::Models;
                            state.sidebarActive = false;
                            state.modelSelection = 0;
                            for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                        } else {
                            state.sidebarActive = true;
                            state.sidebarSelection = 0;
                        }
                    } else {
                        int conv = uiHitConversation(state, ty);
                        if (conv >= 0) {
                            if (state.sidebarActive && state.sidebarSelection == 1 && state.conversationSelection == conv) {
                                loadConversation(state, conv);
                                state.screen = Screen::Chat;
                                state.sidebarActive = false;
                            } else {
                                state.conversationSelection = conv;
                                state.sidebarActive = true;
                                state.sidebarSelection = 1;
                            }
                        } else if (ty >= Layout::bottomBtnY && ty < Layout::bottomBtnY + Layout::bottomBtnH) {
                            int btnIdx = (tx < 150 + state.sidebarOffset) ? 0 : 1;
                            if (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == btnIdx) {
                                if (btnIdx == 0) down |= HidNpadButton_X;
                                else down |= HidNpadButton_Plus;
                            } else {
                                state.sidebarActive = true;
                                state.sidebarSelection = 2;
                                state.sidebarBottomSelection = btnIdx;
                            }
                        }
                    }
                } else {
                    // ── Main panel ──
                    if (state.config.token.empty()) {
                        int listX = mainPaneX + 380;
                        if (tx >= listX && tx < listX + 400) {
                            if (ty >= 360 && ty < 406) down |= HidNpadButton_Y;
                            else if (ty >= 420 && ty < 466) down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::Chat) {
                        if (ty >= Theme::screenH - Theme::inputH) down |= HidNpadButton_A;
                    } else if (state.screen == Screen::Options) {
                        int opt = uiHitOption(ty);
                        if (opt >= 0) {
                            if (!state.sidebarActive && state.menuSelection == opt) {
                                state.touchFlashIndex = opt;
                                state.touchFlashUntil = SDL_GetTicks() + 200;
                                down |= HidNpadButton_A;
                            } else {
                                state.menuSelection = opt;
                                state.sidebarActive = false;
                            }
                        }
                    } else if (state.screen == Screen::Models) {
                        int idx = uiHitModel(ty);
                        if (idx >= 0) {
                            if (!state.sidebarActive && state.modelSelection == idx) {
                                state.sidebarActive = false;
                                down |= HidNpadButton_A;
                            } else {
                                state.modelSelection = idx;
                                state.sidebarActive = false;
                            }
                        }
                    } else if (state.screen == Screen::Languages) {
                        int idx = uiHitLanguage(state, ty);
                        if (idx >= 0) {
                            if (!state.sidebarActive && state.languageSelection == idx) {
                                state.sidebarActive = false;
                                down |= HidNpadButton_A;
                            } else {
                                state.languageSelection = idx;
                                state.sidebarActive = false;
                            }
                        }
                    } else if (state.screen == Screen::Usage) {
                        if (ty >= Theme::screenH - Theme::inputH) {
                            if (tx < mainPaneX + 180) down |= HidNpadButton_A;
                            else down |= HidNpadButton_B;
                        }
                    } else if (state.screen == Screen::ConfirmDelete) {
                        int dlgY = (Theme::screenH - Layout::dlgH) / 2;
                        if (ty >= dlgY + 135 && ty < dlgY + 181) down |= HidNpadButton_A;
                        else if (ty >= dlgY + 190 && ty < dlgY + 236) down |= HidNpadButton_B;
                    }
                }
            } else if (event.type == SDL_FINGERMOTION && state.touchActive) {
                float delta = event.tfinger.y - state.lastTouchY;
                state.lastTouchY = event.tfinger.y;
                int tx = (int)(event.tfinger.x * Theme::screenW);

                if (tx < sidebarRight) {
                    static float dragAccumSide = 0;
                    dragAccumSide -= delta * 18.0f;
                    int total = (int)state.conversations.size();
                    if (total > 0 && std::abs(dragAccumSide) >= 1.0f) {
                        int step = (int)dragAccumSide;
                        state.sidebarFirstIndex = std::max(0, std::min(state.sidebarFirstIndex + step, total - Layout::convVisible));
                        dragAccumSide -= step;
                    }
                } else if (state.screen == Screen::Chat) {
                    state.scrollOffset -= (int)(delta * 900.0f);
                } else {
                    static float dragAccum = 0;
                    dragAccum -= delta * 15.0f;
                    if (std::abs(dragAccum) >= 1.0f) {
                        int step = (int)dragAccum;
                        if (state.screen == Screen::Languages)
                            state.languageFirstIndex = std::max(0, std::min(state.languageFirstIndex + step, LANGUAGE_COUNT - Layout::langVisible));
                        else if (state.screen == Screen::Models)
                            state.modelSelection = std::min(MODEL_COUNT - 1, std::max(0, state.modelSelection + step));
                        else if (state.screen == Screen::Options)
                            state.menuSelection = std::min(Layout::optCount - 1, std::max(0, state.menuSelection + step));
                        dragAccum -= step;
                    }
                }
            } else if (event.type == SDL_FINGERUP) {
                state.touchActive = false;
            }
        }

        const u64 upMask   = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
        const u64 downMask = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
        if (!(held & (upMask | downMask))) state.repeatDirection = 0;
        bool navUp   = repeatNavigation(state, down, held, upMask, -1);
        bool navDown = repeatNavigation(state, down, held, downMask, 1);

        // Sidebar slide animation
        if (state.sidebarVisible) {
            if (state.sidebarOffset < 0) { state.sidebarOffset += 40; if (state.sidebarOffset > 0) state.sidebarOffset = 0; }
        } else {
            if (state.sidebarOffset > -Theme::sidebarW) { state.sidebarOffset -= 40; if (state.sidebarOffset < -Theme::sidebarW) state.sidebarOffset = -Theme::sidebarW; }
        }

        // ── Controls ──
        if (state.config.token.empty()) {
            if (down & HidNpadButton_Plus) running = false;
            if ((down & HidNpadButton_A) && !state.busy.load()) {
                bool created = false;
                state.config = loadConfig(created);
                state.status = state.config.token.empty()
                    ? uiText(state.config, "add_token_first")
                    : uiText(state.config, "config_reloaded");
            }
            if ((down & HidNpadButton_Y) && !state.busy.load()) {
                std::string token;
                if (openTokenKeyboard(state.config, token)) {
                    state.config.token = token;
                    if (saveConfig(state.config)) state.status = uiText(state.config, "token_saved");
                    else { state.config.token.clear(); state.status = uiText(state.config, "save_error"); }
                }
            }
        } else {
            if ((down & HidNpadButton_X) && !state.busy.load()) {
                beginConversation(state);
                state.status = uiText(state.config, "new_conv_status");
                state.screen = Screen::Chat;
                state.sidebarActive = false;
            }
            if (down & HidNpadButton_Plus) { state.screen = Screen::Options; state.menuSelection = 0; state.sidebarActive = false; }
            if (down & HidNpadButton_Minus) {
                state.sidebarVisible = !state.sidebarVisible;
                if (!state.sidebarVisible) state.sidebarActive = false;
            }

            if ((down & HidNpadButton_L) && state.screen == Screen::Chat) {
                if (state.sidebarActive && state.sidebarSelection == 1) {
                    if (!state.conversations.empty() && state.conversationSelection >= 0 &&
                        state.conversationSelection < (int)state.conversations.size())
                        state.screen = Screen::ConfirmDelete;
                } else {
                    for (size_t i = 0; i < state.conversations.size(); ++i)
                        if (state.conversations[i].id == state.conversationId) {
                            state.conversationSelection = (int)i;
                            state.screen = Screen::ConfirmDelete;
                            break;
                        }
                }
            }

            const u64 leftMask  = HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft;
            const u64 rightMask = HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight;
            if ((down & leftMask) && !state.sidebarActive && state.sidebarVisible && state.screen == Screen::Chat) {
                state.sidebarActive = true;
                state.sidebarSelection = 1;
            }
            if ((down & rightMask) && state.sidebarActive) {
                if (state.sidebarSelection != 2 || state.sidebarBottomSelection == 1) {
                    state.sidebarActive = false;
                }
            }

            if (state.sidebarActive) {
                int convCount = (int)state.conversations.size();
                if (navUp) {
                    if (state.sidebarSelection == 0) { state.sidebarSelection = 2; state.sidebarBottomSelection = 0; }
                    else if (state.sidebarSelection == 1) {
                        if (state.conversationSelection > 0) state.conversationSelection--;
                        else state.sidebarSelection = 0;
                    } else {
                        if (convCount > 0) { state.sidebarSelection = 1; state.conversationSelection = convCount - 1; }
                        else state.sidebarSelection = 0;
                    }
                }
                if (navDown) {
                    if (state.sidebarSelection == 0) {
                        if (convCount > 0) { state.sidebarSelection = 1; state.conversationSelection = 0; }
                        else { state.sidebarSelection = 2; state.sidebarBottomSelection = 0; }
                    } else if (state.sidebarSelection == 1) {
                        if (state.conversationSelection < convCount - 1) state.conversationSelection++;
                        else { state.sidebarSelection = 2; state.sidebarBottomSelection = 0; }
                    } else state.sidebarSelection = 0;
                }
                if (state.sidebarSelection == 2) {
                    if (down & (HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft)) state.sidebarBottomSelection = 0;
                    if (down & (HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight)) state.sidebarBottomSelection = 1;
                }
                if (down & HidNpadButton_A) {
                    if (state.sidebarSelection == 0) {
                        state.screen = Screen::Models; state.sidebarActive = false; state.modelSelection = 0;
                        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    } else if (state.sidebarSelection == 1) {
                        if (state.conversationSelection >= 0 && state.conversationSelection < convCount) {
                            loadConversation(state, state.conversationSelection);
                            state.screen = Screen::Chat; state.sidebarActive = false;
                        }
                    } else {
                        if (state.sidebarBottomSelection == 0 && !state.busy.load()) {
                            beginConversation(state);
                            state.status = uiText(state.config, "new_conv_status");
                            state.screen = Screen::Chat; state.sidebarActive = false;
                        } else if (state.sidebarBottomSelection == 1) {
                            state.screen = Screen::Options; state.menuSelection = 0; state.sidebarActive = false;
                        }
                    }
                }
                if (down & HidNpadButton_B) state.sidebarActive = false;
            } else if (state.screen == Screen::Chat) {
                if ((down & HidNpadButton_A) && !state.busy.load() && !state.recording) {
                    std::string input;
                    if (openKeyboard(state.config, input)) {
                        if (state.messages.empty())
                            state.conversationTitle = input.substr(0, std::min((size_t)28, input.size()));
                        state.messages.push_back({"user", input, nowText()});
                        state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                        storeCurrentConversation(state);
                        state.scrollOffset = 1000000;
                        startRequest(state);
                    }
                }

                // ── Voice dictation: hold R to record ──
                if ((down & HidNpadButton_R) && !state.recording && !state.busy.load() && !state.sttBusy.load()) {
                    if (state.micAvailable) {
                        audioStartCapture();
                        state.recording = true;
                        state.recordingStart = SDL_GetTicks();
                        state.status = uiText(state.config, "mic_recording");
                    } else {
                        state.status = uiText(state.config, "mic_no_device");
                    }
                }
                if (state.recording && !(held & HidNpadButton_R)) {
                    std::vector<uint8_t> wav = audioStopCapture();
                    state.recording = false;
                    if (!wav.empty()) {
                        startTranscription(state, std::move(wav));
                    } else {
                        state.status = uiText(state.config, "mic_error");
                    }
                }
                // Auto-stop after 15 seconds
                if (state.recording && SDL_GetTicks() - state.recordingStart > 15000) {
                    std::vector<uint8_t> wav = audioStopCapture();
                    state.recording = false;
                    if (!wav.empty()) {
                        startTranscription(state, std::move(wav));
                    }
                }

                int speed = 32;
                if (held & (HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_L)) {
                    speed = 120;
                }
                if (held & upMask) state.scrollOffset -= speed;
                if (held & downMask) state.scrollOffset += speed;
            } else if (state.screen == Screen::Options) {
                if (navUp) state.menuSelection = (state.menuSelection - 1 + Layout::optCount) % Layout::optCount;
                if (navDown) state.menuSelection = (state.menuSelection + 1) % Layout::optCount;
                if (down & HidNpadButton_B) state.screen = Screen::Chat;
                if (down & HidNpadButton_A) {
                    if (state.menuSelection == 0) {
                        state.screen = Screen::Models; state.modelSelection = 0;
                        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    } else if (state.menuSelection == 1) {
                        state.screen = Screen::Languages; state.languageSelection = 0;
                        for (int i = 0; i < LANGUAGE_COUNT; ++i) if (state.config.language == LANGUAGES[i].code) state.languageSelection = i;
                    } else if (state.menuSelection == 2) {
                        state.status = uiText(state.config, "loading_quota");
                        startQuotaFetch(state);
                        state.screen = Screen::Usage;
                    } else if (state.menuSelection == 3) {
                        std::string token;
                        if (openTokenKeyboard(state.config, token)) { state.config.token = token; saveConfig(state.config); }
                    } else if (state.menuSelection == 4) {
                        std::string image = findLatestAlbumImage();
                        if (image.empty()) { state.status = uiText(state.config, "no_capture"); state.screen = Screen::Chat; }
                        else {
                            std::string question;
                            if (openKeyboard(state.config, question)) {
                                if (state.messages.empty()) state.conversationTitle = uiText(state.config, "capture_title");
                                state.messages.push_back({"user", "[Screenshot] " + question, nowText()});
                                state.estimatedTokens += (unsigned long)(question.size() / 4 + 1);
                                storeCurrentConversation(state);
                                state.screen = Screen::Chat;
                                state.scrollOffset = 1000000;
                                startRequest(state, image);
                            }
                        }
                    } else running = false;
                }
            } else if (state.screen == Screen::Models) {
                if (navUp) state.modelSelection = (state.modelSelection - 1 + MODEL_COUNT) % MODEL_COUNT;
                if (navDown) state.modelSelection = (state.modelSelection + 1) % MODEL_COUNT;
                if (down & HidNpadButton_B) state.screen = Screen::Options;
                if (down & HidNpadButton_A) {
                    state.config.model = MODELS[state.modelSelection];
                    saveConfig(state.config);
                    state.status = uiText(state.config, "model_selected") + state.config.model;
                    state.screen = Screen::Chat;
                }
            } else if (state.screen == Screen::Languages) {
                if (navUp) state.languageSelection = (state.languageSelection - 1 + LANGUAGE_COUNT) % LANGUAGE_COUNT;
                if (navDown) state.languageSelection = (state.languageSelection + 1) % LANGUAGE_COUNT;
                if (down & HidNpadButton_B) state.screen = Screen::Options;
                if (down & HidNpadButton_A) {
                    state.config.language = LANGUAGES[state.languageSelection].code;
                    saveConfig(state.config);
                    state.status = uiText(state.config, "lang_selected") + std::string(LANGUAGES[state.languageSelection].name);
                    state.screen = Screen::Chat;
                }
            } else if (state.screen == Screen::Usage) {
                if (down & HidNpadButton_A) startQuotaFetch(state);
                if (down & HidNpadButton_B) state.screen = Screen::Options;
            } else if (state.screen == Screen::ConfirmDelete) {
                if (down & HidNpadButton_B) state.screen = Screen::Chat;
                if (down & HidNpadButton_A) {
                    int convCount = (int)state.conversations.size();
                    if (state.conversationSelection >= 0 && state.conversationSelection < convCount) {
                        bool wasCurrent = state.conversations[state.conversationSelection].id == state.conversationId;
                        state.conversations.erase(state.conversations.begin() + state.conversationSelection);
                        saveConversations(state.conversations);
                        if (wasCurrent) {
                            state.messages.clear();
                            state.conversationId = newId();
                            state.conversationTitle = uiText(state.config, "new_conversation");
                            state.conversationCreated = nowText();
                        }
                        state.conversationSelection = std::min(state.conversationSelection,
                            std::max(0, (int)state.conversations.size() - 1));
                    }
                    state.screen = Screen::Chat;
                }
            }
        }

        // ── Async results ──
        {
            std::lock_guard<std::mutex> lock(state.resultMutex);
            if (state.resultReady) {
                state.messages.push_back({state.resultError ? "error" : "assistant", state.resultText, nowText()});
                if (!state.resultError) {
                    ++state.requestCount;
                    state.estimatedTokens += (unsigned long)(state.resultText.size() / 4 + 1);
                }
                state.status = state.resultError ? uiText(state.config, "request_failed")
                                                 : uiText(state.config, "response_received");
                state.resultReady = false;
                state.scrollOffset = 1000000;
                storeCurrentConversation(state);
            }
        }

        // ── STT (voice transcription) results ──
        {
            std::lock_guard<std::mutex> lock(state.sttMutex);
            if (state.sttResultReady) {
                if (state.sttResultError) {
                    state.status = uiText(state.config, "mic_error");
                } else if (!state.sttResultText.empty()) {
                    // Inject the transcribed text as a user message and send
                    std::string input = state.sttResultText;
                    if (state.messages.empty())
                        state.conversationTitle = input.substr(0, std::min((size_t)28, input.size()));
                    state.messages.push_back({"user", input, nowText()});
                    state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                    storeCurrentConversation(state);
                    state.scrollOffset = 1000000;
                    startRequest(state);
                    state.status = uiText(state.config, "ai_thinking");
                }
                state.sttResultReady = false;
            }
        }

        // Ensure viewport follows selection for D-pad/Joystick navigation
        {
            // Sidebar
            int totalConvs = (int)state.conversations.size();
            int maxFirstSide = std::max(0, totalConvs - Layout::convVisible);
            if (state.conversationSelection < state.sidebarFirstIndex) {
                state.sidebarFirstIndex = state.conversationSelection;
            } else if (state.conversationSelection >= state.sidebarFirstIndex + Layout::convVisible) {
                state.sidebarFirstIndex = state.conversationSelection - Layout::convVisible + 1;
            }
            state.sidebarFirstIndex = std::max(0, std::min(state.sidebarFirstIndex, maxFirstSide));

            // Languages
            int maxFirstLang = std::max(0, LANGUAGE_COUNT - Layout::langVisible);
            if (state.languageSelection < state.languageFirstIndex) {
                state.languageFirstIndex = state.languageSelection;
            } else if (state.languageSelection >= state.languageFirstIndex + Layout::langVisible) {
                state.languageFirstIndex = state.languageSelection - Layout::langVisible + 1;
            }
            state.languageFirstIndex = std::max(0, std::min(state.languageFirstIndex, maxFirstLang));
        }

        renderApp(renderer, fonts, qrTexture, state);
        SDL_Delay(16);
    }

    while (state.busy.load() || state.sttBusy.load()) SDL_Delay(20);
    storeCurrentConversation(state);
    audioExit();
    clearTextureCache();
    if (qrTexture) SDL_DestroyTexture(qrTexture);
    for (TTF_Font* f : fonts.body.fonts)  TTF_CloseFont(f);
    for (TTF_Font* f : fonts.small.fonts) TTF_CloseFont(f);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    plExit();
    curl_global_cleanup();
    if (R_SUCCEEDED(romfsRc)) romfsExit();
    fsdevUnmountAll();
    socketExit();
    return 0;
}
