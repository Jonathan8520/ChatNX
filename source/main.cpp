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
#include "pairing_server.h"
#include "stb_image.h"
#include <thread>
#include <mutex>
#include <atomic>

// ============================================================================
//  MAIN LOOP — initialization, input (pad + touch), rendering.
// ============================================================================

static std::atomic<bool> g_qrDownloading(false);
static std::atomic<bool> g_qrBytesReady(false);
static std::vector<unsigned char> g_qrBytes;
static std::mutex g_qrBytesMutex;
static Uint32 g_lastQrRetryAt = 0;
static Uint32 g_ipCheckAt = 0;   // throttle for re-resolving the local IP on the pairing screen

struct QRDownloaderData {
    std::string ip;
};

static int SDLCALL qrDownloader(void* data) {
    QRDownloaderData* job = static_cast<QRDownloaderData*>(data);
    std::vector<unsigned char> bytes;
    if (downloadQRCode(job->ip, bytes)) {
        std::lock_guard<std::mutex> lock(g_qrBytesMutex);
        g_qrBytes = std::move(bytes);
        g_qrBytesReady = true;
    }
    g_qrDownloading = false;
    delete job;
    return 0;
}

// Per-axis auto-repeat. `dir`/`axisDir`/`axisAt` refer to ONE axis (vertical or
// horizontal), so up/down and left/right repeat independently — a diagonal stick
// hold keeps stepping vertically even while a horizontal component is also held.
static bool repeatAxis(u64 down, u64 held, u64 mask, int dir, int& axisDir, Uint32& axisAt) {
    Uint32 now = SDL_GetTicks();
    if (down & mask) {
        axisDir = dir;
        axisAt = now + 360;
        return true;
    }
    if ((held & mask) && axisDir == dir && now >= axisAt) {
        axisAt = now + 90;
        return true;
    }
    return false;
}

static bool selectedImageIsValid(const AppState& state) {
    return state.selectedImageMessage >= 0 &&
           state.selectedImageMessage < (int)state.messages.size() &&
           !state.messages[state.selectedImageMessage].imagePath.empty();
}

static bool hasImageMessage(const AppState& state) {
    for (const Message& message : state.messages) {
        if (!message.imagePath.empty()) return true;
    }
    return false;
}

static int nextImageMessage(const AppState& state, int after) {
    int count = (int)state.messages.size();
    if (count == 0) return -1;
    for (int step = 1; step <= count; ++step) {
        int idx = (after + step + count) % count;
        if (!state.messages[idx].imagePath.empty()) return idx;
    }
    return -1;
}

// Next/previous image message from `from` (dir +1/-1), wrapping. For browsing the
// images of a conversation in the full-screen viewer.
static int stepImageMessage(const AppState& state, int from, int dir) {
    int count = (int)state.messages.size();
    if (count == 0) return -1;
    for (int step = 1; step <= count; ++step) {
        int idx = ((from + dir * step) % count + count) % count;
        if (!state.messages[idx].imagePath.empty()) return idx;
    }
    return -1;
}

static int countImageMessages(const AppState& state) {
    int n = 0;
    for (const Message& m : state.messages) if (!m.imagePath.empty()) ++n;
    return n;
}

// Per-frame animation for a smooth image grid: eases the pixel scroll toward the
// selection (revealing it when it just moved) and glides the hover highlight to the
// selected cell. Runs every frame while the grid screen is active.
// Grid DOWN: normally one row straight down, same column. But the last row of a
// 3-column grid is often short (1 or 2 cells), and there is no cell under column
// 2/3 — without this the cursor would just refuse to move. Land on the last image
// instead, so DOWN always reaches the bottom row.
static int gridDown(int selection, int total) {
    if (selection + 3 < total)             return selection + 3;   // cell straight below
    if (selection / 3 < (total - 1) / 3)   return total - 1;       // short last row below us
    return selection;                                              // already on the last row
}

static void animateGrid(int total, int selection, GridView& v) {
    using namespace Layout;
    int totalRows = (total + 2) / 3;
    float maxScroll = std::max(0.0f, (float)(totalRows * gridRowH - gridGapY - gridViewH));
    if (selection != v.lastSel) {   // reveal on button-nav; a drag leaves scroll alone
        float top = (float)((selection / 3) * gridRowH);
        float bot = top + gridCardH;
        if (top < v.scrollTarget)              v.scrollTarget = top;
        else if (bot > v.scrollTarget + gridViewH) v.scrollTarget = bot - gridViewH;
        v.lastSel = selection;
    }
    v.scrollTarget = std::max(0.0f, std::min(v.scrollTarget, maxScroll));
    v.scroll += (v.scrollTarget - v.scroll) * 0.28f;
    { float d = v.scroll - v.scrollTarget; if (d < 0) d = -d; if (d < 0.5f) v.scroll = v.scrollTarget; }
    // The selection highlight is the shared cross-pane hover (drawn in renderApp),
    // so grid <-> sidebar glides too; here we only ease the scroll.
}

static void scrollToSelectedImage(AppState& state, const FontChain& font, bool smooth = false) {
    if (!selectedImageIsValid(state)) return;
    const int chatAreaH = Theme::screenH - Theme::headerH - Theme::inputH;
    const int maxBubbleW = 680;
    int y = 20;
    for (int i = 0; i < state.selectedImageMessage; ++i) {
        y += messageHeight(font, state.messages[i], maxBubbleW) + 15;
    }
    int bubbleH = messageHeight(font, state.messages[state.selectedImageMessage], maxBubbleW);
    int target = state.scrollOffset;
    if (y < state.scrollOffset + 20) {
        target = std::max(0, y - 20);
    } else if (y + bubbleH > state.scrollOffset + chatAreaH - 20) {
        target = std::max(0, y + bubbleH - chatAreaH + 20);
    }
    if (smooth) { state.scrollAnimTarget = target; state.scrollVelocity = 0; }
    else        { state.scrollOffset = target; state.scrollAnimTarget = -1; }
}

// Analyse an already-extracted capture: ask for a question, attach the image to a
// new user message and send it (jumps to Chat). Returns false if the keyboard was
// cancelled — the caller decides where to return. `image` is a file already in the
// images dir; it becomes the message's image on send, or is removed on cancel.
static bool analyzeCapture(AppState& state, const std::string& image) {
    std::string question;
    if (!openKeyboard(state.config, question)) {
        remove(image.c_str());   // cancelled: drop the orphaned copy
        return false;
    }
    if (state.messages.empty()) state.conversationTitle = uiText(state.config, "capture_title");
    // No "[Screenshot]" tag: the image is shown in the bubble and sent to the model,
    // and the conversation is already titled "Screenshot analysis" — the prefix was
    // redundant and never translated. Just carry the user's own question.
    state.messages.push_back({"user", question, nowText(), image});
    state.messages.back().born = SDL_GetTicks();
    state.estimatedTokens += (unsigned long)(question.size() / 4 + 1);
    storeCurrentConversation(state);
    state.screen = Screen::Chat;
    state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
    startRequest(state, image);
    return true;
}

// Open the conversation a gallery image belongs to, then highlight & scroll to it.
static void goToImageConversation(AppState& state, const GalleryImage& gi, const FontChain& font) {
    int idx = -1;
    for (int i = 0; i < (int)state.conversations.size(); ++i)
        if (state.conversations[i].id == gi.convId) { idx = i; break; }
    if (idx < 0) return;
    loadConversation(state, idx);
    state.screen = Screen::Chat;
    for (int i = 0; i < (int)state.messages.size(); ++i)
        if (state.messages[i].imagePath == gi.path) { state.selectedImageMessage = i; break; }
    scrollToSelectedImage(state, font);
}

// Collect every image across all conversations (newest first) for the gallery.
static void buildGalleryList(AppState& state) {
    storeCurrentConversation(state);   // flush the on-screen chat so its images are included
    state.galleryImages.clear();
    for (const auto& c : state.conversations)                              // conversations are MRU (newest first)
        for (auto it = c.messages.rbegin(); it != c.messages.rend(); ++it) // newest message first within a chat
            if (!it->imagePath.empty())
                state.galleryImages.push_back({it->imagePath, c.id, it->role == "assistant"});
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

    // No token yet = unconfigured -> land on the pairing screen (a real screen,
    // NOT a token-cleared Chat). The token is never emptied to show pairing.
    if (state.config.token.empty()) state.screen = Screen::Pairing;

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

    if (state.screen == Screen::Pairing) {
        state.localIP = getLocalIP();
        startPairingServer(state);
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
        if (g_qrBytesReady.load()) {
            std::vector<unsigned char> bytes;
            {
                std::lock_guard<std::mutex> lock(g_qrBytesMutex);
                bytes = std::move(g_qrBytes);
                g_qrBytesReady = false;
            }
            if (!bytes.empty()) {
                int w = 0, h = 0, channels = 0;
                unsigned char* data = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &channels, 4);
                if (data) {
                    SDL_Surface* qrSurface = SDL_CreateRGBSurfaceFrom(
                        data, w, h, 32, w * 4,
                        0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000
                    );
                    if (qrSurface) {
                        SDL_Texture* newTex = SDL_CreateTextureFromSurface(renderer, qrSurface);
                        if (newTex) {
                            if (qrTexture) SDL_DestroyTexture(qrTexture);
                            qrTexture = newTex;
                        }
                        SDL_FreeSurface(qrSurface);
                    }
                    stbi_image_free(data);
                }
            }
        }

        // The pairing server stays up while on the pairing screen OR while the
        // conversation modal is open over it (dialogReturnScreen == Pairing), so
        // it doesn't blink "server inactive" behind the modal.
        bool onPairing = (state.screen == Screen::Pairing) ||
                         ((state.screen == Screen::ConversationMenu ||
                           state.screen == Screen::ConfirmDelete) &&
                          state.dialogReturnScreen == Screen::Pairing);
        if (onPairing) {
            // Re-resolve the local IP periodically (Wi-Fi may go up or down). On a
            // change, the cached QR is stale -> drop it so it re-downloads.
            if (SDL_GetTicks() >= g_ipCheckAt) {
                g_ipCheckAt = SDL_GetTicks() + 2000;
                std::string ip = getLocalIP();
                if (ip != state.localIP) {
                    state.localIP = ip;
                    if (qrTexture) { SDL_DestroyTexture(qrTexture); qrTexture = nullptr; }
                }
            }
            if (!isPairingServerRunning()) startPairingServer(state);

            // QR only with a real IP (127.0.0.1 = no Wi-Fi). Downloaded once and
            // cached across visits (same URL -> instant re-open).
            bool haveWifi = (state.localIP != "127.0.0.1" && !state.localIP.empty());
            if (haveWifi && !qrTexture && !g_qrDownloading.load() && SDL_GetTicks() >= g_lastQrRetryAt) {
                g_qrDownloading = true;
                g_lastQrRetryAt = SDL_GetTicks() + 4000; // retry every 4 seconds if it fails
                QRDownloaderData* job = new QRDownloaderData{state.localIP};
                SDL_Thread* thread = SDL_CreateThreadWithStackSize(
                    qrDownloader, "qr-downloader", 2 * 1024 * 1024, job);
                if (thread) {
                    SDL_DetachThread(thread);
                } else {
                    g_qrDownloading = false;
                    delete job;
                }
            }

            std::string newToken;
            if (checkNewToken(newToken)) {
                state.config.token = newToken;
                saveConfig(state.config);        // save on the main thread only
                showToast(state, uiText(state.config, "token_saved"), Theme::success);
                state.screen = Screen::Chat;
                stopPairingServer();
            }
        } else if (isPairingServerRunning()) {
            stopPairingServer();  // left the pairing screen -> stop the server
        }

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
                // The tap action is resolved on release (FINGERUP), and only if the
                // finger didn't travel far enough to count as a scroll -- so a scroll
                // that starts on top of a button no longer fires that button.
                state.touchActive = true;
                state.lastTouchY  = event.tfinger.y;
                state.touchStartX = event.tfinger.x;
                state.touchStartY = event.tfinger.y;
                state.touchMoved  = false;
                state.scrollVelocity = 0.0f;  // grabbing the screen stops any glide
                state.scrollAnimTarget = -1;  // ...and cancels a targeted image scroll
            } else if (event.type == SDL_FINGERMOTION && state.touchActive) {
                float delta = event.tfinger.y - state.lastTouchY;
                state.lastTouchY = event.tfinger.y;
                int tx = (int)(event.tfinger.x * Theme::screenW);
                // Beyond a small threshold, the gesture is a scroll, not a tap.
                if (std::abs(event.tfinger.x - state.touchStartX) * Theme::screenW > 12.0f ||
                    std::abs(event.tfinger.y - state.touchStartY) * Theme::screenH > 12.0f)
                    state.touchMoved = true;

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
                    float move = -delta * 900.0f;
                    state.scrollResidue += move;
                    int step = (int)state.scrollResidue;
                    state.scrollOffset += step;
                    state.scrollResidue -= step;
                    // Remember the flick speed so the list keeps gliding on release.
                    state.scrollVelocity = state.scrollVelocity * 0.5f + move * 0.5f;
                } else if (state.screen == Screen::Usage) {
                    // Touch-drag the per-resource usage list (same feel as chat).
                    // The renderer clamps the upper bound and writes it back.
                    static float usageResidue = 0.0f;
                    usageResidue += -delta * 900.0f;
                    int step = (int)usageResidue;
                    state.usageScroll += step;
                    usageResidue -= step;
                    if (state.usageScroll < 0) { state.usageScroll = 0; usageResidue = 0; }
                } else if (state.screen == Screen::Screenshots || state.screen == Screen::Gallery) {
                    // Smooth pixel drag for the image grids (same feel as chat).
                    GridView& v = (state.screen == Screen::Gallery) ? state.galView : state.scrView;
                    int cnt = (state.screen == Screen::Gallery) ? (int)state.galleryImages.size()
                                                                : (int)state.screenshotEntries.size();
                    int totalRows = (cnt + 2) / 3;
                    float maxS = std::max(0.0f, (float)(totalRows * Layout::gridRowH - Layout::gridGapY - Layout::gridViewH));
                    v.scroll = std::max(0.0f, std::min(v.scroll - delta * 900.0f, maxS));
                    v.scrollTarget = v.scroll;   // don't let animateGrid ease it back
                } else {
                    // Only lists that actually overflow scroll on drag (Languages);
                    // Options/Models fit on screen so a drag there must not move the cursor.
                    static float dragAccum = 0;
                    dragAccum -= delta * 15.0f;
                    if (std::abs(dragAccum) >= 1.0f) {
                        int step = (int)dragAccum;
                        if (state.screen == Screen::Languages)
                            state.languageFirstIndex = std::max(0, std::min(state.languageFirstIndex + step, LANGUAGE_COUNT - Layout::langVisible));
                        dragAccum -= step;
                    }
                }
            } else if (event.type == SDL_FINGERUP) {
                bool wasTap = state.touchActive && !state.touchMoved;
                state.touchActive = false;
                if (!wasTap) continue;   // it was a scroll/drag, not a tap
                int tx = (int)(state.touchStartX * Theme::screenW);
                int ty = (int)(state.touchStartY * Theme::screenH);

                // Full-screen image viewer (no sidebar): tap the left/right fifth to
                // browse when in a preview, tap the middle to close. Synthesize the
                // button so the ImageViewer handler does the work.
                if (state.screen == Screen::ImageViewer) {
                    bool browsable = (state.imageViewerReturn == Screen::Screenshots ||
                                      state.imageViewerReturn == Screen::Gallery ||
                                      (state.imageViewerReturn == Screen::Chat && countImageMessages(state) > 1));
                    if (browsable && tx < Theme::screenW / 5)          down |= HidNpadButton_Left;
                    else if (browsable && tx > Theme::screenW * 4 / 5) down |= HidNpadButton_Right;
                    else                                               down |= HidNpadButton_B;
                    continue;
                }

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
                    if (state.screen == Screen::Pairing) {
                        // Pairing screen: a tap on the bottom bar opens the token
                        // keyboard (Y). Scanning the QR with a phone is the primary
                        // path and needs no touch zones here.
                        if (ty >= Theme::screenH - Theme::inputH) down |= HidNpadButton_Y;
                    } else if (state.screen == Screen::Chat) {
                        int msg = uiHitChatImage(state, fonts.body, tx, ty);
                        if (msg >= 0 && msg < (int)state.messages.size()) {
                            state.selectedImageMessage = msg;
                            state.imageViewerPath = state.messages[msg].imagePath;
                            state.imageViewerReturn = Screen::Chat; state.imageViewerTemp.clear();
                            state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; state.viewerSlide = 0.0f; state.screen = Screen::ImageViewer;
                        } else if (ty >= Theme::screenH - Theme::inputH) {
                            down |= HidNpadButton_A;
                        }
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
                    } else if (state.screen == Screen::ImageEngine) {
                        int idx = uiHitImageEngine(ty);
                        if (idx >= 0) {
                            if (!state.sidebarActive && state.imageEngineSelection == idx) {
                                state.sidebarActive = false;
                                down |= HidNpadButton_A;
                            } else {
                                state.imageEngineSelection = idx;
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
                    } else if (state.screen == Screen::Screenshots) {
                        int idx = uiHitScreenshot(state, tx, ty);
                        if (idx >= 0) {
                            if (!state.sidebarActive && state.screenshotSelection == idx) {
                                state.sidebarActive = false;
                                down |= HidNpadButton_A;
                            } else {
                                state.screenshotSelection = idx;
                                state.sidebarActive = false;
                            }
                        }
                    } else if (state.screen == Screen::Gallery) {
                        int idx = uiHitGallery(state, tx, ty);
                        if (idx >= 0) {
                            if (!state.sidebarActive && state.gallerySelection == idx) {
                                state.sidebarActive = false;
                                down |= HidNpadButton_A;   // second tap on the selected image → go to chat
                            } else {
                                state.gallerySelection = idx;
                                state.sidebarActive = false;
                            }
                        }
                    } else if (state.screen == Screen::Usage) {
                        if (ty >= Theme::screenH - Theme::inputH) {
                            if (tx < mainPaneX + 180) down |= HidNpadButton_A;
                            else down |= HidNpadButton_B;
                        }
                    } else if (state.screen == Screen::ConversationMenu) {
                        int dlgY = (Theme::screenH - Layout::dlgH) / 2;
                        if (ty >= dlgY + 135 && ty < dlgY + 181) {
                            state.deleteDialogSelection = 0;
                            down |= HidNpadButton_A;
                        } else if (ty >= dlgY + 190 && ty < dlgY + 236) {
                            state.deleteDialogSelection = 1;
                            down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::ConfirmDelete) {
                        int dlgY = (Theme::screenH - Layout::dlgH) / 2;
                        if (ty >= dlgY + 135 && ty < dlgY + 181) down |= HidNpadButton_A;
                        else if (ty >= dlgY + 190 && ty < dlgY + 236) down |= HidNpadButton_B;
                    }
                }
            }
        }

        const u64 upMask    = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
        const u64 downMask  = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
        const u64 leftMask  = HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft;
        const u64 rightMask = HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight;

        if (!(held & (upMask | downMask)))   state.repeatDirV = 0;
        if (!(held & (leftMask | rightMask))) state.repeatDirH = 0;
        bool navUp    = repeatAxis(down, held, upMask,   -1, state.repeatDirV, state.repeatAtV);
        bool navDown  = repeatAxis(down, held, downMask,  1, state.repeatDirV, state.repeatAtV);
        bool navLeft  = repeatAxis(down, held, leftMask, -1, state.repeatDirH, state.repeatAtH);
        bool navRight = repeatAxis(down, held, rightMask, 1, state.repeatDirH, state.repeatAtH);

        // Sidebar slide animation
        if (state.sidebarVisible) {
            if (state.sidebarOffset < 0) { state.sidebarOffset += 40; if (state.sidebarOffset > 0) state.sidebarOffset = 0; }
        } else {
            if (state.sidebarOffset > -Theme::sidebarW) { state.sidebarOffset -= 40; if (state.sidebarOffset < -Theme::sidebarW) state.sidebarOffset = -Theme::sidebarW; }
        }

        // ── Controls ──
        if (state.screen == Screen::Pairing && !state.sidebarActive) {
            // Pairing navigates like any other screen: + -> Options, Left -> sidebar
            // (handled by the normal controls once sidebarActive). B goes back to
            // Options WITHOUT touching the token (it was never cleared).
            if (down & HidNpadButton_Plus) {
                state.screen = Screen::Options;
                state.menuSelection = 0;
            }
            if (down & HidNpadButton_Minus) {   // toggle the sidebar, like every other screen
                state.sidebarVisible = !state.sidebarVisible;
                if (!state.sidebarVisible) state.sidebarActive = false;
            }
            // Left focuses the sidebar. This screen owns its control block (the shared
            // one lives in the sidebarActive branch below, which we're not in yet), so
            // the activation must happen here. Reset to the top entry so it matches
            // every other settings screen.
            if ((down & (HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft))
                    && state.sidebarVisible) {
                state.sidebarActive = true;
                state.sidebarSelection = 1;
                state.conversationSelection = 0;
            }
            if (down & HidNpadButton_B) {
                // Back to Settings, like every other settings sub-screen (not to chat).
                state.screen = Screen::Options;
                state.menuSelection = 4;   // token row (index 4)
            }
            if ((down & HidNpadButton_Y) && !state.busy.load()) {
                std::string token;
                if (openTokenKeyboard(state.config, token)) {
                    if (isValidPuterToken(token)) {
                        Config updated = state.config;
                        updated.token = token;
                        if (saveConfig(updated)) {
                            state.config = updated;
                            showToast(state, uiText(state.config, "token_saved"), Theme::success);
                            state.screen = Screen::Chat;
                            stopPairingServer();
                        }
                        else { showToast(state, uiText(state.config, "save_error"), Theme::error); }
                    } else {
                        showToast(state, uiText(state.config, "token_invalid_format"), Theme::error);
                    }
                }
            }
        } else {
            if ((down & HidNpadButton_X) && !state.busy.load() && !state.config.token.empty()) {
                beginConversation(state);
                showToast(state, uiText(state.config, "new_conv_status"), Theme::accentCyan);
                state.screen = Screen::Chat;
                state.sidebarActive = false;
            }
            if (down & HidNpadButton_Plus) { state.screen = Screen::Options; state.menuSelection = 0; state.sidebarActive = false; }
            if (down & HidNpadButton_Minus) {
                state.sidebarVisible = !state.sidebarVisible;
                if (!state.sidebarVisible) state.sidebarActive = false;
            }

            // Y edits the highlighted conversation from ANY screen where the
            // sidebar is focused on it (Chat or a settings screen). The modal is
            // drawn over that screen (see dialogReturnScreen), not forced onto Chat.
            // Skip if a modal is already open, or Y would re-open it endlessly.
            if ((down & HidNpadButton_Y) && state.sidebarActive && state.sidebarSelection == 1 &&
                state.screen != Screen::ConversationMenu && state.screen != Screen::ConfirmDelete) {
                if (!state.conversations.empty() && state.conversationSelection >= 0 &&
                    state.conversationSelection < (int)state.conversations.size()) {
                    state.dialogReturnScreen = state.screen;
                    state.screen = Screen::ConversationMenu;
                    state.deleteDialogScale = 0.0f;
                    state.deleteDialogClosing = false;
                    state.deleteDialogSelection = 0;
                }
            }

            const u64 leftMask  = HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft;
            const u64 rightMask = HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight;
            bool openSidebarFromChat = (!state.sidebarActive && state.screen == Screen::Chat &&
                                        state.selectedImageMessage < 0 && (down & HidNpadButton_B));
            bool closedSidebarFromRight = false;
            if (((down & leftMask) || openSidebarFromChat) && !state.sidebarActive && state.sidebarVisible &&
                (state.screen == Screen::Chat || state.screen == Screen::Options ||
                 state.screen == Screen::Models || state.screen == Screen::ImageEngine ||
                 state.screen == Screen::Languages ||
                 state.screen == Screen::Usage || state.screen == Screen::Pairing)) {
                state.sidebarActive = true;
                state.selectedImageMessage = -1;
                state.sidebarSelection = 1;
                if (state.screen != Screen::Chat) {
                    state.conversationSelection = 0;
                }
            }
            if ((down & rightMask) && state.sidebarActive &&
                (state.screen == Screen::Chat || state.screen == Screen::Options ||
                state.screen == Screen::Models || state.screen == Screen::ImageEngine ||
                state.screen == Screen::Languages ||
                 state.screen == Screen::Usage || state.screen == Screen::Pairing ||
                 state.screen == Screen::Screenshots || state.screen == Screen::Gallery)) {
                if (state.sidebarSelection != 2 || state.sidebarBottomSelection == 1) {
                    state.sidebarActive = false;
                    closedSidebarFromRight = true;
                    state.repeatDirH = 0;   // a still-held right must not auto-repeat into the grid/list (was landing one cell over)
                }
            }

            if (state.sidebarActive &&
                (state.screen == Screen::Chat || state.screen == Screen::Options ||
                 state.screen == Screen::Models || state.screen == Screen::ImageEngine ||
                 state.screen == Screen::Languages ||
                 state.screen == Screen::Usage || state.screen == Screen::Pairing ||
                 state.screen == Screen::Screenshots || state.screen == Screen::Gallery)) {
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
                        // With no token the chat can't open (it would flash for one
                        // frame then bounce back to pairing) -> ignore the click.
                        if (!state.config.token.empty() && state.conversationSelection >= 0 &&
                            state.conversationSelection < convCount) {
                            loadConversation(state, state.conversationSelection);
                            state.screen = Screen::Chat; state.sidebarActive = false;
                        }
                    } else {
                        if (state.sidebarBottomSelection == 0 && !state.busy.load() && !state.config.token.empty()) {
                            beginConversation(state);
                            showToast(state, uiText(state.config, "new_conv_status"), Theme::accentCyan);
                            state.screen = Screen::Chat; state.sidebarActive = false;
                        } else if (state.sidebarBottomSelection == 1) {
                            state.screen = Screen::Options; state.menuSelection = 0; state.sidebarActive = false;
                        }
                    }
                }
                if ((down & HidNpadButton_B) && !openSidebarFromChat) {
                    updateSelectionToCurrent(state);
                    // No token -> straight back to pairing (no one-frame chat flash).
                    state.screen = state.config.token.empty() ? Screen::Pairing : Screen::Chat;
                    state.sidebarSelection = 1;
                    state.sidebarActive = false;
                }
            } else if (state.screen == Screen::Chat) {
                if (!selectedImageIsValid(state)) state.selectedImageMessage = -1;
                if ((down & rightMask) && !closedSidebarFromRight && hasImageMessage(state)) {
                    state.selectedImageMessage = nextImageMessage(state, state.selectedImageMessage);
                    scrollToSelectedImage(state, fonts.body, true);   // smooth glide to the image
                }
                if ((down & HidNpadButton_B) && state.selectedImageMessage >= 0) {
                    state.selectedImageMessage = -1;
                }
                if ((held & (upMask | downMask)) && state.selectedImageMessage >= 0) {
                    state.selectedImageMessage = -1;
                }
                if ((down & HidNpadButton_A) && selectedImageIsValid(state)) {
                    state.imageViewerPath = state.messages[state.selectedImageMessage].imagePath;
                    state.imageViewerReturn = Screen::Chat; state.imageViewerTemp.clear();
                    state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; state.viewerSlide = 0.0f; state.screen = Screen::ImageViewer;
                } else if ((down & HidNpadButton_A) && !state.busy.load() && !state.recording && !state.sttBusy.load()) {
                    std::string input;
                    if (openKeyboard(state.config, input)) {
                        if (state.messages.empty())
                            state.conversationTitle = utf8Truncate(input, 28);
                        state.messages.push_back({"user", input, nowText()});
                        state.messages.back().born = SDL_GetTicks();
                        state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                        storeCurrentConversation(state);
                        state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
                        startSmartRequest(state);
                    }
                }
                if ((down & HidNpadButton_L) && !state.busy.load() && !state.recording && !state.sttBusy.load()) {
                    state.screenshotEntries = getAlbumImagesList();
                    state.screenshotSelection = 0;
                    state.scrView = GridView{};   // reset smooth scroll + hover
                    state.screen = Screen::Screenshots;
                }

                // ── Voice dictation: hold R to record ──
                if ((down & HidNpadButton_R) && !state.recording && !state.busy.load() && !state.sttBusy.load()) {
                    if (state.micAvailable) {
                        audioStartCapture();
                        state.recording = true;
                        state.recordingStart = SDL_GetTicks();
                        state.status = uiText(state.config, "mic_recording");
                    } else {
                        showToast(state, uiText(state.config, "mic_no_device"), Theme::warning);
                    }
                }
                if (state.recording && !(held & HidNpadButton_R)) {
                    std::vector<uint8_t> wav = audioStopCapture();
                    state.recording = false;
                    if (!wav.empty()) {
                        startTranscription(state, std::move(wav));
                    } else {
                        // Empty = no usable input: the Switch's phantom "DeviceIn"
                        // with no real mic, or pure silence. Same message either way.
                        showToast(state, uiText(state.config, "mic_no_device"), Theme::warning);
                    }
                }
                // Auto-stop at the recording cap (MIC_MAX_SECONDS, constants.h)
                if (state.recording && SDL_GetTicks() - state.recordingStart > (Uint32)MIC_MAX_SECONDS * 1000) {
                    std::vector<uint8_t> wav = audioStopCapture();
                    state.recording = false;
                    if (!wav.empty()) {
                        startTranscription(state, std::move(wav));
                    }
                }

                int speed = 32;
                if (held & (HidNpadButton_ZL | HidNpadButton_ZR)) {
                    speed = 120;
                }
                if (held & (upMask | downMask)) { state.scrollVelocity = 0; state.scrollAnimTarget = -1; }  // D-pad overrides glide
                if (held & upMask) state.scrollOffset -= speed;
                if (held & downMask) state.scrollOffset += speed;
            } else if (state.screen == Screen::ImageViewer) {
                bool shotPreview = (state.imageViewerReturn == Screen::Screenshots);
                bool galPreview  = (state.imageViewerReturn == Screen::Gallery);
                // ZR / ZL: zoom the image in / out (hold for continuous zoom).
                if (held & HidNpadButton_ZR) state.viewerZoom *= 1.04f;
                if (held & HidNpadButton_ZL) state.viewerZoom /= 1.04f;
                if (state.viewerZoom > 4.0f) state.viewerZoom = 4.0f;
                if (state.viewerZoom < 0.6f) state.viewerZoom = 0.6f;
                bool zoomed = state.viewerZoom > 1.01f;
                if (!zoomed) { state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; }

                // When zoomed in, the D-pad/stick PANS the image (camera style); the
                // pan is clamped to the image edges by the renderer. When at fit,
                // left/right browses to the previous/next image instead.
                if (zoomed) {
                    const float sp = 16.0f;
                    if (held & leftMask)  state.viewerPanX += sp;
                    if (held & rightMask) state.viewerPanX -= sp;
                    if (held & upMask)    state.viewerPanY += sp;
                    if (held & downMask)  state.viewerPanY -= sp;
                }
                // Left/right: browse the underlying list (only when not zoomed).
                if (!zoomed && shotPreview && (navLeft || navRight)) {
                    int total = (int)state.screenshotEntries.size();
                    int ns = state.screenshotSelection + (navRight ? 1 : -1);
                    if (ns >= 0 && ns < total) {
                        std::string img = loadAlbumImage(state.screenshotEntries[ns]);
                        if (!img.empty()) {
                            state.screenshotSelection = ns;
                            if (!state.imageViewerTemp.empty()) remove(state.imageViewerTemp.c_str());
                            state.imageViewerTemp = img;
                            state.imageViewerPath = img;
                            state.viewerSlide = navRight ? 55.0f : -55.0f; state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f;   // slide the new image in
                        }
                    }
                } else if (!zoomed && galPreview && (navLeft || navRight)) {
                    int total = (int)state.galleryImages.size();
                    int ns = state.gallerySelection + (navRight ? 1 : -1);
                    if (ns >= 0 && ns < total) {
                        state.gallerySelection = ns;
                        state.imageViewerPath = state.galleryImages[ns].path;
                        state.viewerSlide = navRight ? 55.0f : -55.0f; state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f;
                    }
                } else if (!zoomed && state.imageViewerReturn == Screen::Chat && (navLeft || navRight)) {
                    // Browse the images of the conversation itself.
                    int ni = stepImageMessage(state, state.selectedImageMessage, navRight ? 1 : -1);
                    if (ni >= 0) {
                        state.selectedImageMessage = ni;
                        state.imageViewerPath = state.messages[ni].imagePath;
                        state.viewerSlide = navRight ? 55.0f : -55.0f; state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f;
                    }
                }
                if (shotPreview && (down & HidNpadButton_A)) {
                    // A = Choisir: analyse this capture. The preview copy becomes the
                    // message image (don't delete it); on cancel, go back to the grid.
                    std::string image = state.imageViewerTemp;
                    state.imageViewerTemp.clear();
                    state.imageViewerReturn = Screen::Chat;
                    if (!analyzeCapture(state, image))
                        state.screen = Screen::Screenshots;
                } else if (galPreview && (down & HidNpadButton_A)
                           && state.gallerySelection < (int)state.galleryImages.size()) {
                    // A = go to the conversation this image came from.
                    state.imageViewerReturn = Screen::Chat;
                    goToImageConversation(state, state.galleryImages[state.gallerySelection], fonts.body);
                } else if (down & (HidNpadButton_B | HidNpadButton_A)) {
                    state.screen = state.imageViewerReturn;
                    if (!state.imageViewerTemp.empty()) {   // album preview copy: don't leave it behind
                        remove(state.imageViewerTemp.c_str());
                        state.imageViewerTemp.clear();
                    }
                    state.imageViewerReturn = Screen::Chat;
                }
            } else if (state.screen == Screen::Options) {
                if (navUp) state.menuSelection = (state.menuSelection - 1 + Layout::optCount) % Layout::optCount;
                if (navDown) state.menuSelection = (state.menuSelection + 1) % Layout::optCount;
                if (down & HidNpadButton_B) state.screen = Screen::Chat;
                if (down & HidNpadButton_A) {
                    if (state.menuSelection == 0) {
                        state.screen = Screen::Models; state.modelSelection = 0;
                        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    } else if (state.menuSelection == 1) {
                        state.screen = Screen::ImageEngine; state.imageEngineSelection = IMAGE_ENGINE_COUNT;  // default: custom row
                        for (int i = 0; i < IMAGE_ENGINE_COUNT; ++i)
                            if (state.config.imageDriver == IMAGE_ENGINES[i].driver
                                && state.config.imageModel == IMAGE_ENGINES[i].model) state.imageEngineSelection = i;
                    } else if (state.menuSelection == 2) {
                        state.screen = Screen::Languages; state.languageSelection = 0;
                        for (int i = 0; i < LANGUAGE_COUNT; ++i) if (state.config.language == LANGUAGES[i].code) state.languageSelection = i;
                    } else if (state.menuSelection == 3) {
                        state.status = uiText(state.config, "loading_quota");
                        startQuotaFetch(state);
                        state.usageScroll = 0;
                        state.screen = Screen::Usage;
                    } else if (state.menuSelection == 4) {
                        state.screen = Screen::Pairing;  // keep the token; pairing is its own screen
                    } else if (state.menuSelection == 5) {
                        buildGalleryList(state);
                        state.gallerySelection = 0; state.galView = GridView{};
                        state.screen = Screen::Gallery;
                    } else running = false;   // index 6 = quit
                }
            } else if (state.screen == Screen::Models) {
                // MODEL_COUNT built-in rows + 1 trailing "custom model" row.
                int modelRows = MODEL_COUNT + 1;
                if (navUp) state.modelSelection = (state.modelSelection - 1 + modelRows) % modelRows;
                if (navDown) state.modelSelection = (state.modelSelection + 1) % modelRows;
                if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 0; }
                if (down & HidNpadButton_A) {
                    if (state.modelSelection < MODEL_COUNT) {
                        state.config.model = MODELS[state.modelSelection];
                        saveConfig(state.config);
                        showToast(state, uiText(state.config, "model_selected") + state.config.model, Theme::success);
                        state.screen = Screen::Chat;
                    } else {
                        // Custom row: type any Puter model ID by hand (prefilled with
                        // the current model). Empty input or cancel keeps the old one.
                        std::string custom;
                        if (openModelKeyboard(state.config, state.config.model, custom) && !custom.empty()) {
                            state.config.model = custom;
                            saveConfig(state.config);
                            showToast(state, uiText(state.config, "model_selected") + state.config.model, Theme::success);
                            state.screen = Screen::Chat;
                        }
                    }
                }
            } else if (state.screen == Screen::ImageEngine) {
                int engineRows = IMAGE_ENGINE_COUNT + 1;  // + trailing "custom driver" row
                if (navUp) state.imageEngineSelection = (state.imageEngineSelection - 1 + engineRows) % engineRows;
                if (navDown) state.imageEngineSelection = (state.imageEngineSelection + 1) % engineRows;
                if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 1; }
                if (down & HidNpadButton_A) {
                    if (state.imageEngineSelection < IMAGE_ENGINE_COUNT) {
                        state.config.imageDriver = IMAGE_ENGINES[state.imageEngineSelection].driver;
                        state.config.imageModel  = IMAGE_ENGINES[state.imageEngineSelection].model;
                        saveConfig(state.config);
                        showToast(state, std::string(uiText(state.config, "engine_selected")) + IMAGE_ENGINES[state.imageEngineSelection].label, Theme::success);
                        state.screen = Screen::Options; state.menuSelection = 1;
                    } else {
                        // Custom row: type any Puter image driver ID by hand (prefilled
                        // with the current one). Empty input or cancel keeps the old one.
                        std::string custom;
                        if (openDriverKeyboard(state.config, state.config.imageDriver, custom) && !custom.empty()) {
                            state.config.imageDriver = custom;
                            state.config.imageModel.clear();   // a hand-typed driver picks its own default model
                            saveConfig(state.config);
                            showToast(state, std::string(uiText(state.config, "engine_selected")) + custom, Theme::success);
                            state.screen = Screen::Options; state.menuSelection = 1;
                        }
                    }
                }
            } else if (state.screen == Screen::Languages) {
                if (navUp) state.languageSelection = (state.languageSelection - 1 + LANGUAGE_COUNT) % LANGUAGE_COUNT;
                if (navDown) state.languageSelection = (state.languageSelection + 1) % LANGUAGE_COUNT;
                if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 2; }
                if (down & HidNpadButton_A) {
                    state.config.language = LANGUAGES[state.languageSelection].code;
                    saveConfig(state.config);
                    showToast(state, uiText(state.config, "lang_selected") + std::string(LANGUAGES[state.languageSelection].name), Theme::success);
                    state.screen = Screen::Chat;
                }
            } else if (state.screen == Screen::Usage) {
                if (down & HidNpadButton_A) startQuotaFetch(state);
                if (down & HidNpadButton_Y) {   // cycle sort: cost -> count -> name
                    state.usageSortMode = (state.usageSortMode + 1) % 3;
                    state.usageScroll = 0;      // re-sorting jumps the list; start from the top
                }
                if (navUp)   state.usageScroll = std::max(0, state.usageScroll - 48);
                if (navDown) state.usageScroll += 48;   // upper bound clamped by the renderer
                if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 3; }
            } else if (state.screen == Screen::ConversationMenu) {
                if (navUp || navDown) {
                    state.deleteDialogSelection = 1 - state.deleteDialogSelection;
                }
                if (down & HidNpadButton_B) {                  // dismiss → fade out
                    state.deleteDialogClosing = true;
                    state.deleteDialogPendingAction = 0;
                }
                if (down & HidNpadButton_A) {
                    if (state.deleteDialogSelection == 0) {    // Rename → fade out, then keyboard
                        state.deleteDialogClosing = true;
                        state.deleteDialogPendingAction = 2;
                    } else {                                   // Delete → confirm content
                        state.screen = Screen::ConfirmDelete;
                        state.deleteDialogSelection = 1;
                    }
                }
            } else if (state.screen == Screen::ConfirmDelete) {
                if (navUp || navDown) {
                    state.deleteDialogSelection = 1 - state.deleteDialogSelection;
                }
                if (down & HidNpadButton_B) {
                    state.deleteDialogClosing = true;
                    state.deleteDialogPendingAction = 0;
                }
                if (down & HidNpadButton_A) {
                    state.deleteDialogClosing = true;
                    state.deleteDialogPendingAction = (state.deleteDialogSelection == 0) ? 1 : 0;
                }
            } else if (state.screen == Screen::Screenshots) {
                int totalScr = (int)state.screenshotEntries.size();
                if (totalScr > 0) {
                    if (navUp) {
                        if (state.screenshotSelection >= 3) state.screenshotSelection -= 3;
                    }
                    if (navDown) {
                        state.screenshotSelection = gridDown(state.screenshotSelection, totalScr);
                    }
                    if (navLeft) {
                        if (state.screenshotSelection % 3 != 0) state.screenshotSelection -= 1;
                        else if (state.sidebarVisible) {   // leftmost column: reveal the sidebar
                            state.sidebarActive = true; state.sidebarSelection = 1; state.conversationSelection = 0; state.repeatDirH = 0;
                        }
                    }
                    if (navRight && !closedSidebarFromRight) {   // the right that closed the sidebar must not also step the grid
                        if (state.screenshotSelection + 1 < totalScr) state.screenshotSelection += 1;
                    }
                }
                if (down & HidNpadButton_B) {
                    state.screen = Screen::Chat;
                }
                // Y: full-screen preview of the highlighted capture before analysing it.
                if ((down & HidNpadButton_Y) && totalScr > 0 && state.screenshotSelection >= 0 && state.screenshotSelection < totalScr) {
                    std::string image = loadAlbumImage(state.screenshotEntries[state.screenshotSelection]);
                    if (!image.empty()) {
                        state.imageViewerPath   = image;
                        state.imageViewerTemp   = image;            // preview copy: removed when the viewer closes
                        state.imageViewerReturn = Screen::Screenshots;
                        state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; state.viewerSlide = 0.0f; state.screen = Screen::ImageViewer;
                    } else {
                        showToast(state, uiText(state.config, "no_capture"), Theme::warning);
                    }
                }
                if ((down & HidNpadButton_A) && totalScr > 0 && state.screenshotSelection >= 0 && state.screenshotSelection < totalScr) {
                    std::string image = loadAlbumImage(state.screenshotEntries[state.screenshotSelection]);
                    if (image.empty()) {
                        showToast(state, uiText(state.config, "no_capture"), Theme::warning);
                        state.screen = Screen::Chat;
                    } else {
                        requestThumbnail(image);        // it will land in the gallery: thumbnail it now
                        analyzeCapture(state, image);   // keyboard → send (Chat), or cancel → stay on the grid
                    }
                }
            } else if (state.screen == Screen::Gallery) {
                int total = (int)state.galleryImages.size();
                if (total > 0) {
                    if (navUp    && state.gallerySelection >= 3)         state.gallerySelection -= 3;
                    if (navDown)  state.gallerySelection = gridDown(state.gallerySelection, total);
                    if (navLeft) {
                        if (state.gallerySelection % 3 != 0) state.gallerySelection -= 1;
                        else if (state.sidebarVisible) {   // leftmost column: reveal the sidebar
                            state.sidebarActive = true; state.sidebarSelection = 1; state.conversationSelection = 0; state.repeatDirH = 0;
                        }
                    }
                    if (navRight && !closedSidebarFromRight && state.gallerySelection + 1 < total)  state.gallerySelection += 1;
                }
                if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 5; }
                if (total > 0 && state.gallerySelection >= 0 && state.gallerySelection < total) {
                    const GalleryImage& gi = state.galleryImages[state.gallerySelection];
                    if (down & HidNpadButton_Y) {   // browsable full-screen preview
                        state.imageViewerPath   = gi.path;
                        state.imageViewerTemp.clear();          // real file: never delete on close
                        state.imageViewerReturn = Screen::Gallery;
                        state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; state.viewerSlide = 0.0f; state.screen = Screen::ImageViewer;
                    }
                    if (down & HidNpadButton_A)   // jump to the conversation the image came from
                        goToImageConversation(state, gi, fonts.body);
                }
            }
        }

        // Smooth targeted scroll: ease scrollOffset toward scrollAnimTarget (set when
        // cycling chat images with >), so the image glides into view instead of jumping.
        if (state.scrollAnimTarget >= 0 && state.screen == Screen::Chat) {
            int tgt  = std::min(state.scrollAnimTarget, std::max(0, state.chatMaxScroll));  // don't chase past the end
            int diff = tgt - state.scrollOffset;
            if (diff > -2 && diff < 2) {
                state.scrollOffset = tgt;
                state.scrollAnimTarget = -1;
            } else {
                state.scrollOffset += (int)(diff * 0.30f) + (diff > 0 ? 1 : -1);
            }
        }

        // Inertial chat scroll: keep gliding after the finger lifts, decaying to
        // rest and stopping cleanly at the ends (clamped to last frame's max).
        if (state.screen == Screen::Chat && !state.touchActive &&
            (state.scrollVelocity > 0.5f || state.scrollVelocity < -0.5f)) {
            state.scrollResidue += state.scrollVelocity;
            int step = (int)state.scrollResidue;
            state.scrollOffset += step;
            state.scrollResidue -= step;
            state.scrollVelocity *= 0.90f;
            if (state.scrollOffset <= 0) {
                state.scrollOffset = 0; state.scrollVelocity = 0; state.scrollResidue = 0;
            } else if (state.scrollOffset >= state.chatMaxScroll) {
                state.scrollOffset = state.chatMaxScroll; state.scrollVelocity = 0; state.scrollResidue = 0;
            }
        }

        // ── Async results ──
        {
            std::lock_guard<std::mutex> lock(state.resultMutex);
            if (state.resultReady) {
                // A generated image comes back as raw bytes; write the file HERE on
                // the main thread (Horizon fsdev is not thread-safe) and turn it into
                // an inline image message that opens in the ImageViewer on tap. A
                // failed write degrades to an error bubble rather than a silent drop.
                bool hadImageBytes = !state.resultImageBytes.empty();
                std::string imgPath;
                if (hadImageBytes) {
                    imgPath = saveGeneratedImage(state.resultImageBytes);
                    state.resultImageBytes.clear();
                }
                bool isImage = !imgPath.empty();
                // Thumbnail it now, while the user is still reading the reply,
                // rather than leaving it for a future gallery visit to pay for.
                if (isImage) requestThumbnail(imgPath);
                bool isError = state.resultError || (hadImageBytes && !isImage);
                Message reply = isImage
                    ? Message{"assistant", "", nowText(), imgPath}
                    : Message{isError ? "error" : "assistant",
                              isError
                                  ? netErrorText(state.config,
                                                 state.resultError ? state.resultErrorCode : NetError::BadResponse,
                                                 state.resultApiDetail)
                                  : state.resultText,
                              nowText(), ""};
                if (!isError) {
                    ++state.requestCount;
                    if (!isImage)
                        state.estimatedTokens += (unsigned long)(state.resultText.size() / 4 + 1);
                }

                // Deliver to the conversation that actually asked. If the user has
                // switched away while the request was in flight, append it to that
                // chat (on disk) instead of the one now on screen.
                bool sameConv = state.pendingConvId.empty()
                             || state.pendingConvId == state.conversationId;
                if (sameConv) {
                    state.messages.push_back(reply);
                    state.messages.back().born = SDL_GetTicks();
                    state.status = isError ? uiText(state.config, "request_failed")
                                           : uiText(state.config, "response_received");
                    state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
                    storeCurrentConversation(state);
                } else {
                    deliverToConversation(state, state.pendingConvId, reply);
                }

                state.resultReady = false;
            }
        }

        // ── STT (voice transcription) results ──
        {
            std::lock_guard<std::mutex> lock(state.sttMutex);
            if (state.sttResultReady) {
                if (state.sttResultError) {
                    state.status = uiText(state.config, "mic_error");
                } else if (!state.sttResultText.empty()) {
                    // Inject the transcribed text as a user message and send. Route to
                    // the conversation the user was in when they SPOKE, not the one now
                    // on screen — otherwise switching chats mid-transcription dropped
                    // the message (and its answer) into the wrong discussion.
                    std::string input = state.sttResultText;
                    Message userMsg{"user", input, nowText()};
                    userMsg.born = SDL_GetTicks();
                    state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);

                    bool switchedAway = !state.sttConvId.empty() && state.sttConvId != state.conversationId;
                    if (switchedAway) {
                        // The user left the chat they spoke in. Deliver there (not to the
                        // one now on screen) and run the request against it.
                        bool exists = std::any_of(state.conversations.begin(), state.conversations.end(),
                                                  [&](const Conversation& c) { return c.id == state.sttConvId; });
                        if (exists) {
                            deliverToConversation(state, state.sttConvId, userMsg);
                        } else {
                            // It was a brand-new empty chat, discarded on the switch —
                            // recreate it (common case: speak in a fresh chat, switch away).
                            Conversation c{state.sttConvId, utf8Truncate(input, 28),
                                           state.sttConvCreated, nowText(), {userMsg}};
                            state.conversations.insert(state.conversations.begin(), c);
                            saveConversations(state.conversations);
                            updateSelectionToCurrent(state);   // inserting at front shifted the on-screen chat's index
                        }
                        startSmartRequestFor(state, state.sttConvId);
                    } else {
                        if (state.messages.empty())
                            state.conversationTitle = utf8Truncate(input, 28);
                        state.messages.push_back(userMsg);
                        storeCurrentConversation(state);
                        state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
                        startSmartRequest(state);
                    }
                    state.status = uiText(state.config, "ai_thinking");
                }
                state.sttResultReady = false;
            }
        }

        // Snap a list's viewport to its selection ONLY when that selection just
        // moved (D-pad nav or screen entry). Otherwise leave the viewport where
        // touch scrolling put it, so the finger can scroll past the highlighted
        // row. Bounds are still clamped every frame.
        {
            // Sidebar conversations
            int maxFirstSide = std::max(0, (int)state.conversations.size() - Layout::convVisible);
            if (state.conversationSelection != state.lastConvSel) {
                if (state.conversationSelection < state.sidebarFirstIndex)
                    state.sidebarFirstIndex = state.conversationSelection;
                else if (state.conversationSelection >= state.sidebarFirstIndex + Layout::convVisible)
                    state.sidebarFirstIndex = state.conversationSelection - Layout::convVisible + 1;
                state.lastConvSel = state.conversationSelection;
            }
            state.sidebarFirstIndex = std::max(0, std::min(state.sidebarFirstIndex, maxFirstSide));

            // Languages
            int maxFirstLang = std::max(0, LANGUAGE_COUNT - Layout::langVisible);
            if (state.languageSelection != state.lastLangSel) {
                if (state.languageSelection < state.languageFirstIndex)
                    state.languageFirstIndex = state.languageSelection;
                else if (state.languageSelection >= state.languageFirstIndex + Layout::langVisible)
                    state.languageFirstIndex = state.languageSelection - Layout::langVisible + 1;
                state.lastLangSel = state.languageSelection;
            }
            state.languageFirstIndex = std::max(0, std::min(state.languageFirstIndex, maxFirstLang));

        }

        // Smooth image grids: ease the scroll every frame while active.
        if (state.screen == Screen::Screenshots)
            animateGrid((int)state.screenshotEntries.size(), state.screenshotSelection, state.scrView);
        else if (state.screen == Screen::Gallery)
            animateGrid((int)state.galleryImages.size(), state.gallerySelection, state.galView);

        // Dialog (conversation menu / confirm-delete) fade in and out. Both
        // screens share one animation; on a completed fade-out the pending
        // action fires: 0 = dismiss, 1 = delete, 2 = rename.
        if (state.screen == Screen::ConversationMenu || state.screen == Screen::ConfirmDelete) {
            if (state.deleteDialogClosing) {
                state.deleteDialogScale -= 0.15f;
                if (state.deleteDialogScale <= 0.0f) {
                    state.deleteDialogScale = 0.0f;
                    state.deleteDialogClosing = false;
                    int action = state.deleteDialogPendingAction;
                    state.screen = state.dialogReturnScreen;   // back to the originating screen
                    if (action == 1) {                         // delete conversation
                        state.sidebarActive = false;
                        int convCount = (int)state.conversations.size();
                        if (state.conversationSelection >= 0 && state.conversationSelection < convCount) {
                            const auto& targetConv = state.conversations[state.conversationSelection];
                            for (const auto& m : targetConv.messages) {
                                if (!m.imagePath.empty()) remove(m.imagePath.c_str());
                            }
                            bool wasCurrent = targetConv.id == state.conversationId;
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
                    } else if (action == 2) {                  // rename conversation
                        state.sidebarActive = true;
                        if (state.conversationSelection >= 0 &&
                            state.conversationSelection < (int)state.conversations.size()) {
                            std::string title;
                            if (openTitleKeyboard(state.config,
                                    state.conversations[state.conversationSelection].title, title)) {
                                Conversation& target = state.conversations[state.conversationSelection];
                                target.title = utf8Truncate(title, 80);
                                target.updated = nowText();
                                if (target.id == state.conversationId) state.conversationTitle = target.title;
                                saveConversations(state.conversations);
                            }
                        }
                    } else {                                   // dismiss
                        state.sidebarActive = true;
                    }
                }
            } else {
                state.deleteDialogScale += 0.15f;
                if (state.deleteDialogScale > 1.0f) state.deleteDialogScale = 1.0f;
            }
        }

        // Update chat dim opacity (main pane dims when the sidebar is focused) and
        // the mirror: the sidebar dims when focus is NOT in it.
        if (state.sidebarActive) {
            state.chatFadeOpacity += 0.12f; if (state.chatFadeOpacity > 1.0f) state.chatFadeOpacity = 1.0f;
            state.sidebarDim      -= 0.12f; if (state.sidebarDim < 0.0f)      state.sidebarDim = 0.0f;
        } else {
            state.chatFadeOpacity -= 0.12f; if (state.chatFadeOpacity < 0.0f) state.chatFadeOpacity = 0.0f;
            state.sidebarDim      += 0.12f; if (state.sidebarDim > 1.0f)      state.sidebarDim = 1.0f;
        }
        // Image-viewer next/prev slide eases back to 0.
        state.viewerSlide *= 0.72f;
        if (state.viewerSlide < 0.5f && state.viewerSlide > -0.5f) state.viewerSlide = 0.0f;

        // Route away from a token-less Chat BEFORE rendering, so any handler that
        // set Chat this frame (settings B, picking a model/language, ...) never
        // flashes the chat for one frame before bouncing back to pairing.
        if (state.config.token.empty() && state.screen == Screen::Chat)
            state.screen = Screen::Pairing;

        renderApp(renderer, fonts, qrTexture, state);
        SDL_Delay(16);
    }

    stopPairingServer();
    // Drain EVERY detached network worker before destroying `state` and calling
    // curl_global_cleanup(): the quota and QR threads also hold &state and use curl,
    // so returning while one is still in flight is a use-after-free / curl-after-
    // cleanup. Each worker has its own request timeout, so this cannot hang forever.
    while (state.busy.load() || state.sttBusy.load()
           || state.quotaBusy.load() || g_qrDownloading.load()) SDL_Delay(20);
    storeCurrentConversation(state);
    audioExit();
    shutdownThumbnailPipeline();   // stop the decoder before its textures are freed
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
