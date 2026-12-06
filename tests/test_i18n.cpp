// Localisation: every shipped language loads, and a key missing from a
// translation falls back to English instead of showing the raw key on screen.
// run.sh compiles a copy of i18n.cpp whose romfs path points at a copy of
// romfs/lang, with one extra key ("test_en_only") defined in English only.
#include "check.h"
#include "suites.h"
#include "i18n.h"
#include "constants.h"
#include <cstring>
#include <string>

using check::is;

static Config withLanguage(const char* code) {
    Config c;
    c.language = code;
    return c;
}

int run_i18n() {
    check::reset();
    check::section("all shipped languages load");
    {
        int loaded = 0;
        std::string broken;
        for (const auto& l : LANGUAGES) {
            Config c = withLanguage(l.code);
            const char* t = uiText(c, "options");
            // uiText returns the key itself when nothing was found.
            if (t && *t && std::strcmp(t, "options") != 0) ++loaded;
            else broken += std::string(l.code) + " ";
        }
        is("every language returns a translation", loaded == LANGUAGE_COUNT,
           std::to_string(loaded) + "/" + std::to_string(LANGUAGE_COUNT)
           + (broken.empty() ? "" : "  missing: " + broken), true);
    }

    check::section("English fallback");
    // "test_en_only" exists in the English test copy only (see run.sh); every
    // other language must fall back to it rather than render the bare key.
    {
        Config ja = withLanguage("ja");
        is("ja falls back to English for an untranslated key",
           std::string(uiText(ja, "test_en_only")) == "English only", uiText(ja, "test_en_only"));
        Config fr = withLanguage("fr");
        is("fr uses its own translation",
           std::string(uiText(fr, "back")) != "Back", uiText(fr, "back"), true);
        Config de = withLanguage("de");
        is("de keeps its own translations elsewhere",
           std::string(uiText(de, "options")) != "options", uiText(de, "options"), true);
    }

    check::section("edge cases");
    {
        Config fr = withLanguage("fr");
        is("unknown key -> the key itself (never empty)",
           std::string(uiText(fr, "no_such_key_at_all")) == "no_such_key_at_all");
        Config xx = withLanguage("xx");
        is("unknown language -> English", std::string(uiText(xx, "options")) == "Options",
           uiText(xx, "options"));
    }

    check::section("repeated language switches (ensureLoaded cache)");
    {
        bool stable = true;
        const char* codes[] = {"fr", "ja", "en", "ar", "fr", "de", "en", "fr"};
        for (int pass = 0; pass < 3; ++pass)
            for (const char* code : codes) {
                Config c = withLanguage(code);
                std::string got = uiText(c, "options");
                if (got.empty() || got == "options") stable = false;
                if (std::string(uiText(c, "test_en_only")) != "English only") stable = false;
            }
        is("24 switches: tables stay intact", stable);
    }

    check::section("system keyboard falls back for unrenderable scripts");
    {
        Config en = withLanguage("en");
        for (const char* code : {"he", "ar", "th", "hi"}) {
            Config c = withLanguage(code);
            is((std::string("uiTextKbd(") + code + ") == English").c_str(),
               std::string(uiTextKbd(c, "options")) == std::string(uiText(en, "options")));
        }
        Config fr = withLanguage("fr");
        is("uiTextKbd(fr) keeps French",
           std::string(uiTextKbd(fr, "options")) == std::string(uiText(fr, "options")));
    }

    check::section("formatTimestamp");
    {
        Config fr = withLanguage("fr");
        std::string s = formatTimestamp(fr, "2026-03-15 14:30");
        is("valid date is formatted", !s.empty() && s != "2026-03-15 14:30", s, true);
        is("unparseable input returned as-is", formatTimestamp(fr, "not a date") == "not a date");
        is("out-of-range month returned as-is",
           formatTimestamp(fr, "2026-99-15 14:30") == "2026-99-15 14:30");
    }

    return check::report("i18n");
}
