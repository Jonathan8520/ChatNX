// The console-only modules (system keyboard, album service, microphone) as
// scripted stand-ins for the desktop build. See main_host.cpp.
#include "album.h"
#include "audio.h"
#include "constants.h"
#include "keyboard.h"
#include "util.h"
#include "fakes.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <SDL2/SDL.h>

static std::deque<std::string> g_typed;   // "\x01" = cancel
static int g_keyboardCalls = 0;

void fakeQueueText(const std::string& s) { g_typed.push_back(s); }
int  fakeKeyboardCalls() { return g_keyboardCalls; }

static bool nextTyped(std::string& out) {
    ++g_keyboardCalls;
    if (g_typed.empty()) { printf("[FAKE] keyboard opened with nothing queued: cancel\n"); return false; }
    std::string s = g_typed.front();
    g_typed.pop_front();
    if (s == "\x01") return false;
    out = s;
    return true;
}

bool openKeyboard(const Config&, std::string& output) { return nextTyped(output); }
bool openTitleKeyboard(const Config&, const std::string&, std::string& output) { return nextTyped(output); }

// ---- Album: the files of $CHATNX_ALBUM, newest name first -------------------
std::vector<AppScreenshot> getAlbumImagesList() {
    std::vector<AppScreenshot> out;
    const char* dirPath = getenv("CHATNX_ALBUM");
    if (!dirPath) return out;
    DIR* dir = opendir(dirPath);
    if (!dir) return out;
    while (dirent* e = readdir(dir)) {
        std::string name = e->d_name;
        if (name.size() < 5) continue;
        std::string path = std::string(dirPath) + "/" + name;
        if (!imageExtension(path)) continue;
        AppScreenshot s{};
        s.path = path; s.label = name; s.isService = false;
        out.push_back(s);
    }
    closedir(dir);
    std::sort(out.begin(), out.end(), [](const AppScreenshot& a, const AppScreenshot& b) { return a.label > b.label; });
    return out;
}

std::string loadAlbumImage(const AppScreenshot& entry) {
    std::string data = readFile(entry.path.c_str());
    if (data.empty()) return {};
    mkdir(CONFIG_DIR, 0777);
    mkdir((std::string(CONFIG_DIR) + "/images").c_str(), 0777);
    std::string ext = entry.path.substr(entry.path.rfind('.'));
    std::string out = std::string(CONFIG_DIR) + "/images/img_" + newId() + ext;
    FILE* f = fopen(out.c_str(), "wb");
    if (!f) return {};
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    return out;
}

std::string findLatestAlbumImage() {
    std::vector<AppScreenshot> all = getAlbumImagesList();
    return all.empty() ? std::string() : loadAlbumImage(all.front());
}

// ---- Microphone: $CHATNX_MIC=0 means none; the "recording" is $CHATNX_WAV ---
static bool g_capturing = false;
bool audioInit() { return true; }
void audioExit() {}
bool audioHasDevice() { const char* m = getenv("CHATNX_MIC"); return !m || m[0] != '0'; }
void audioStartCapture() { g_capturing = true; }
bool audioIsCapturing() { return g_capturing; }
std::vector<uint8_t> audioStopCapture() {
    g_capturing = false;
    const char* wav = getenv("CHATNX_WAV");
    if (!wav) return {};
    std::string data = readFile(wav);
    return std::vector<uint8_t>(data.begin(), data.end());
}
