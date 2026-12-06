#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>

#include <cstdio>

#include "app.h"
#include "audio.h"
#include "constants.h"
#include "gfx.h"
#include "store.h"
#include "theme.h"
#include "types.h"
#include "ui.h"
#include "util.h"

// ============================================================================
//  PLATFORM — the console side: services, window, fonts, the controller, the
//  system theme. Everything the app does with them is in app.cpp.
// ============================================================================

// The console's own theme (Basic White or Basic Black).
static bool systemThemeIsDark() {
    ColorSetId id = ColorSetId_Dark;
    if (R_SUCCEEDED(setsysInitialize())) {
        if (R_FAILED(setsysGetColorSetId(&id))) id = ColorSetId_Dark;
        setsysExit();
    }
    return id == ColorSetId_Dark;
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
    if (state.config.dirty && saveConfig(state.config)) state.config.dirty = false;
    state.conversations = loadConversations();
    state.conversationId = newId();
    state.conversationTitle.clear();
    state.conversationCreated = nowText();
    state.systemDark = systemThemeIsDark();

    printf("[CFG] %s, model=%s\n", CONFIG_PATH, state.config.model.c_str());

    Result plRc = plInitialize(PlServiceType_User);
    if (R_FAILED(plRc)) { printf("[FONT] plInitialize: 0x%08x\n", plRc); return 1; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0 || TTF_Init() != 0) {
        printf("[SDL] Init: %s / %s\n", SDL_GetError(), TTF_GetError());
        plExit();
        return 1;
    }

    audioInit();

    SDL_Window* window = SDL_CreateWindow("ChatNX", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          Layout::screenW, Layout::screenH, SDL_WINDOW_FULLSCREEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    // One chain per size. The console's shared fonts first (Latin/Japanese,
    // Chinese, Korean, and NintendoExt for the button glyphs), then the
    // bundled Noto faces for the scripts the console does not ship; per-glyph
    // fallback (gfx.cpp) picks the first font that has each character.
    Fonts fonts;
    auto addSharedFont = [&](PlSharedFontType type) {
        PlFontData fd{};
        if (R_FAILED(plGetSharedFontByType(&fd, type))) return;
        if (TTF_Font* t = TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, (int)fd.size), 1, 28)) fonts.title.fonts.push_back(t);
        if (TTF_Font* b = TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, (int)fd.size), 1, 22)) fonts.body.fonts.push_back(b);
        if (TTF_Font* s = TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, (int)fd.size), 1, 16)) fonts.small.fonts.push_back(s);
    };
    auto addRomfsFont = [&](const char* path) {
        if (R_FAILED(romfsRc)) return;
        if (TTF_Font* t = TTF_OpenFont(path, 28)) fonts.title.fonts.push_back(t);
        if (TTF_Font* b = TTF_OpenFont(path, 22)) fonts.body.fonts.push_back(b);
        if (TTF_Font* s = TTF_OpenFont(path, 16)) fonts.small.fonts.push_back(s);
    };
    addSharedFont(PlSharedFontType_Standard);              // Latin + Japanese (primary)
    addSharedFont(PlSharedFontType_ChineseSimplified);
    addSharedFont(PlSharedFontType_ExtChineseSimplified);
    addSharedFont(PlSharedFontType_ChineseTraditional);
    addSharedFont(PlSharedFontType_KO);
    addSharedFont(PlSharedFontType_NintendoExt);           // controller button glyphs
    addRomfsFont("romfs:/NotoSans.ttf");                   // Vietnamese, Greek and other Latin gaps
    addRomfsFont("romfs:/NotoSansArabic.ttf");
    addRomfsFont("romfs:/NotoSansHebrew.ttf");
    addRomfsFont("romfs:/NotoSansThai.ttf");
    addRomfsFont("romfs:/NotoSansDevanagari.ttf");

    if (!window || !renderer || !fonts.title.primary() || !fonts.body.primary() || !fonts.small.primary()) {
        printf("[SDL] UI creation: %s / %s\n", SDL_GetError(), TTF_GetError());
        return 1;
    }

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    appStart(state);

    AppletFocusState focus = appletGetFocusState();
    while (appletMainLoop()) {
        // Back from the HOME menu: the user may have switched the console's
        // theme meanwhile.
        AppletFocusState nowFocus = appletGetFocusState();
        if (nowFocus == AppletFocusState_InFocus && focus != AppletFocusState_InFocus) {
            bool dark = systemThemeIsDark();
            if (dark != state.systemDark) { state.systemDark = dark; applyTheme(state); }
        }
        focus = nowFocus;

        padUpdate(&pad);
        if (!appFrame(state, fonts, padGetButtonsDown(&pad), padGetButtons(&pad))) break;
        renderApp(renderer, fonts, state);
        SDL_Delay(16);
    }

    appStop(state);
    audioExit();
    shutdownThumbnailPipeline();   // stop the decoder before its textures are freed
    clearTextureCache();
    clearTextCache();
    for (FontChain* chain : {&fonts.title, &fonts.body, &fonts.small})
        for (TTF_Font* f : chain->fonts) TTF_CloseFont(f);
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
