#include "i18n.h"
#include "util.h"

#include <cstdio>
#include <ctime>
#include <string>
#include <unordered_map>

// UI strings live in data files (romfs:/lang/<code>.lang), one "key<TAB>value"
// per line. This scales to any number of languages without touching code: to
// add a language, drop in its .lang file. The active language is loaded on
// demand and cached; English is always kept as the fallback for missing keys.

using LangMap = std::unordered_map<std::string, std::string>;

static LangMap     g_english;
static LangMap     g_current;
static std::string g_currentLang;
static bool        g_englishLoaded = false;

static void parseLangFile(const std::string& code, LangMap& out) {
    out.clear();
    std::string path = "romfs:/lang/" + code + ".lang";
    std::string data = readFile(path.c_str());
    size_t pos = 0;
    while (pos < data.size()) {
        size_t eol = data.find('\n', pos);
        std::string line = data.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
        pos = (eol == std::string::npos) ? data.size() : eol + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();  // tolerate CRLF
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        out.emplace(line.substr(0, tab), line.substr(tab + 1));
    }
}

static void ensureLoaded(const std::string& lang) {
    if (!g_englishLoaded) { parseLangFile("en", g_english); g_englishLoaded = true; }
    if (lang != g_currentLang) {
        if (lang == "en") g_current = g_english;
        else              parseLangFile(lang, g_current);
        g_currentLang = lang;
    }
}

const char* uiText(const Config& cfg, const char* key) {
    ensureLoaded(cfg.language);
    auto it = g_current.find(key);
    if (it != g_current.end() && !it->second.empty()) return it->second.c_str();
    auto en = g_english.find(key);
    if (en != g_english.end()) return en->second.c_str();
    return key;  // last resort: show the raw key rather than nothing
}

const char* uiTextKbd(const Config& cfg, const char* key) {
    // The system keyboard's font can't draw these scripts; fall back to English so
    // the header/guide is legible instead of a row of tofu boxes.
    const std::string& l = cfg.language;
    if (l == "he" || l == "ar" || l == "th" || l == "hi") {
        ensureLoaded(l);   // guarantees g_english is populated (without thrashing g_current)
        auto en = g_english.find(key);
        if (en != g_english.end() && !en->second.empty()) return en->second.c_str();
        return key;
    }
    return uiText(cfg, key);
}

std::string formatTimestamp(const Config& cfg, const std::string& iso) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5) return iso;
    if (y < 1970 || y > 9999 || mo < 1 || mo > 12 || d < 1 || d > 31
        || h < 0 || h > 23 || mi < 0 || mi > 59) return iso;

    std::tm tm{};
    tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d;
    tm.tm_hour = h;        tm.tm_min = mi;
    // Only numeric specifiers are used (%d %m %Y %H %M %I %p), so tm_wday and
    // tm_yday stay unset and no locale month/day name is ever needed — the C
    // locale would render them in English inside a Japanese UI.
    char out[64];
    if (std::strftime(out, sizeof(out), uiText(cfg, "datetime_format"), &tm) == 0) return iso;
    return out;
}
