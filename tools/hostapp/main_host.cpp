// ============================================================================
//  ChatNX desktop runner: the real app (app.cpp, ui.cpp, net.cpp...) on Linux,
//  driven by a script instead of a controller, drawing into an off-screen
//  1280x720 surface that can be saved at any step.
//
//    chatnx_host <script> <output dir>
//
//  Script lines (# starts a comment):
//    press A [frames]        press a button (A B X Y L R ZL ZR PLUS MINUS UP
//                            DOWN LEFT RIGHT, or several joined with +), held
//                            for `frames` frames (default 1)
//    hold BTN / release      keep a button held across the next commands
//    frames N                run N frames with no input
//    wait MS                 run frames for MS milliseconds
//    idle [MS]               run frames until no request is in flight (max MS)
//    type TEXT               the next system keyboard returns TEXT
//    cancel                  the next system keyboard is cancelled
//    tap X Y                 a touch tap at (X, Y)
//    drag X Y0 Y1            a touch drag from (X, Y0) to (X, Y1)
//    shot NAME               save the screen to <output dir>/NAME.bmp
//    systheme dark|light     the console's theme
//    expect SCREEN           fail unless the current screen is SCREEN
//
//  Environment: CHATNX_ALBUM (folder of screenshots), CHATNX_MIC=0 (no
//  microphone), CHATNX_WAV (what the microphone "records"), CHATNX_FONTS (the
//  repo's romfs folder), CHATNX_CJK_FONT (an optional CJK font).
// ============================================================================
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "app.h"
#include "constants.h"
#include "fakes.h"
#include "gfx.h"
#include "store.h"
#include "theme.h"
#include "ui.h"
#include "util.h"

static u64 buttonMask(const std::string& name) {
    static const struct { const char* n; u64 m; } table[] = {
        {"A", HidNpadButton_A}, {"B", HidNpadButton_B}, {"X", HidNpadButton_X}, {"Y", HidNpadButton_Y},
        {"L", HidNpadButton_L}, {"R", HidNpadButton_R}, {"ZL", HidNpadButton_ZL}, {"ZR", HidNpadButton_ZR},
        {"PLUS", HidNpadButton_Plus}, {"MINUS", HidNpadButton_Minus}, {"UP", HidNpadButton_Up},
        {"DOWN", HidNpadButton_Down}, {"LEFT", HidNpadButton_Left}, {"RIGHT", HidNpadButton_Right},
    };
    u64 mask = 0;
    std::stringstream ss(name);
    std::string part;
    while (std::getline(ss, part, '+')) {
        bool found = false;
        for (const auto& t : table) if (part == t.n) { mask |= t.m; found = true; }
        if (!found) { fprintf(stderr, "unknown button %s\n", part.c_str()); exit(2); }
    }
    return mask;
}

static const char* screenName(Screen s) {
    switch (s) {
        case Screen::Notice: return "Notice";        case Screen::Chat: return "Chat";
        case Screen::Options: return "Options";      case Screen::Models: return "Models";
        case Screen::Languages: return "Languages";  case Screen::ConversationMenu: return "ConversationMenu";
        case Screen::ConfirmDelete: return "ConfirmDelete"; case Screen::Screenshots: return "Screenshots";
        case Screen::ImageViewer: return "ImageViewer"; case Screen::Gallery: return "Gallery";
    }
    return "?";
}

struct Runner {
    AppState* state;
    Fonts* fonts;
    SDL_Renderer* renderer;
    SDL_Surface* surface;
    bool running = true;
    u64 lastHeld = 0;
    u64 kept = 0;   // buttons held by "hold"

    void frame(u64 held) {
        if (!running) return;
        held |= kept;
        u64 down = held & ~lastHeld;
        lastHeld = held;
        if (!appFrame(*state, *fonts, down, held)) running = false;
        renderApp(renderer, *fonts, *state);
        SDL_Delay(16);
    }
    void finger(Uint32 type, float x, float y, float dy) {
        SDL_Event e{};
        e.type = type;
        e.tfinger.x = x / Layout::screenW;
        e.tfinger.y = y / Layout::screenH;
        e.tfinger.dy = dy / Layout::screenH;
        SDL_PushEvent(&e);
    }
};

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s <script> <output dir>\n", argv[0]); return 2; }
    const char* fontsDir = getenv("CHATNX_FONTS");
    if (!fontsDir) { fprintf(stderr, "set CHATNX_FONTS to the repo's romfs folder\n"); return 2; }

    curl_global_init(CURL_GLOBAL_DEFAULT);
    bool created = false;
    AppState state;
    state.config = loadConfig(created);
    if (state.config.dirty) saveConfig(state.config);
    state.conversations = loadConversations();
    state.conversationId = newId();
    state.conversationCreated = nowText();
    state.systemDark = true;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0 || TTF_Init() != 0) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, Layout::screenW, Layout::screenH, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    if (!renderer) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1; }

    Fonts fonts;
    auto addFont = [&](const std::string& path) {
        if (TTF_Font* t = TTF_OpenFont(path.c_str(), 28)) fonts.title.fonts.push_back(t);
        if (TTF_Font* b = TTF_OpenFont(path.c_str(), 22)) fonts.body.fonts.push_back(b);
        if (TTF_Font* s = TTF_OpenFont(path.c_str(), 16)) fonts.small.fonts.push_back(s);
    };
    std::string dir = fontsDir;
    addFont(dir + "/NotoSans.ttf");
    if (const char* cjk = getenv("CHATNX_CJK_FONT")) addFont(cjk);
    for (const char* f : {"NotoSansArabic.ttf", "NotoSansHebrew.ttf", "NotoSansThai.ttf", "NotoSansDevanagari.ttf"})
        addFont(dir + "/" + f);
    if (!fonts.body.primary()) { fprintf(stderr, "no font in %s\n", fontsDir); return 1; }

    Runner run{&state, &fonts, renderer, surface};
    std::ifstream script(argv[1]);
    if (!script) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
    std::string outDir = argv[2];

    appStart(state);
    run.frame(0);

    std::string line;
    int lineNo = 0, failures = 0;
    while (run.running && std::getline(script, line)) {
        ++lineNo;
        size_t hash = line.find('#');
        if (hash != std::string::npos && line.compare(0, 4, "type") != 0) line = line.substr(0, hash);
        std::stringstream ss(line);
        std::string cmd;
        if (!(ss >> cmd)) continue;
        printf("[SCRIPT] %d: %s\n", lineNo, line.c_str());
        if (cmd == "press") {
            std::string b; int n = 1;
            ss >> b >> n;
            u64 m = buttonMask(b);
            for (int i = 0; i < std::max(1, n); ++i) run.frame(m);
            run.frame(0);
        } else if (cmd == "hold") {
            std::string b; ss >> b;
            run.kept |= buttonMask(b);
            run.frame(0);
        } else if (cmd == "release") {
            run.kept = 0;
            run.frame(0);
        } else if (cmd == "frames") {
            int n = 1; ss >> n;
            for (int i = 0; i < n; ++i) run.frame(0);
        } else if (cmd == "wait") {
            int ms = 0; ss >> ms;
            Uint32 end = SDL_GetTicks() + ms;
            while (run.running && SDL_GetTicks() < end) run.frame(0);
        } else if (cmd == "idle") {
            int ms = 120000; ss >> ms;
            Uint32 end = SDL_GetTicks() + ms;
            run.frame(0);
            while (run.running && SDL_GetTicks() < end &&
                   (state.busy.load() || state.sttBusy.load() || state.catalogBusy.load())) run.frame(0);
            for (int i = 0; i < 20; ++i) run.frame(0);   // let the result land and fade in
        } else if (cmd == "type") {
            std::string rest;
            std::getline(ss, rest);
            if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
            fakeQueueText(rest);
        } else if (cmd == "cancel") {
            fakeQueueText("\x01");
        } else if (cmd == "tap") {
            float x = 0, y = 0; ss >> x >> y;
            run.finger(SDL_FINGERDOWN, x, y, 0); run.frame(0);
            run.finger(SDL_FINGERUP, x, y, 0);   run.frame(0);
            run.frame(0);
        } else if (cmd == "drag") {
            float x = 0, y0 = 0, y1 = 0; ss >> x >> y0 >> y1;
            run.finger(SDL_FINGERDOWN, x, y0, 0); run.frame(0);
            const int steps = 12;
            for (int i = 1; i <= steps; ++i) {
                float y = y0 + (y1 - y0) * i / steps;
                run.finger(SDL_FINGERMOTION, x, y, (y1 - y0) / steps);
                run.frame(0);
            }
            run.finger(SDL_FINGERUP, x, y1, 0); run.frame(0);
        } else if (cmd == "shot") {
            std::string name; ss >> name;
            run.frame(0);
            std::string path = outDir + "/" + name + ".bmp";
            if (SDL_SaveBMP(surface, path.c_str()) != 0) fprintf(stderr, "save %s: %s\n", path.c_str(), SDL_GetError());
        } else if (cmd == "systheme") {
            std::string t; ss >> t;
            state.systemDark = t != "light";
            applyTheme(state);
            run.frame(0);
        } else if (cmd == "expect") {
            std::string want; ss >> want;
            if (want != screenName(state.screen)) {
                fprintf(stderr, "[SCRIPT] line %d: expected screen %s, got %s\n", lineNo, want.c_str(), screenName(state.screen));
                ++failures;
            }
        } else {
            fprintf(stderr, "[SCRIPT] line %d: unknown command %s\n", lineNo, cmd.c_str());
            return 2;
        }
    }
    printf("[SCRIPT] done, screen=%s, running=%d, failures=%d\n", screenName(state.screen), run.running, failures);
    appStop(state);
    shutdownThumbnailPipeline();
    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
    TTF_Quit();
    SDL_Quit();
    curl_global_cleanup();
    return failures ? 1 : 0;
}
