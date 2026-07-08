#include "i18n.h"
#include "util.h"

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
