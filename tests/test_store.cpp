// Persistence: config.json and the .cnx history. run.sh points CONFIG_DIR and
// friends at a scratch directory (see the generated constants.h), so these tests
// exercise the real load/save code without an SD card.
#include "check.h"
#include "suites.h"
#include "store.h"
#include "constants.h"
#include <cstdio>
#include <string>
#include <vector>

using check::is;

static void writeConfig(const std::string& body) {
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return;
    fputs(body.c_str(), f);
    fclose(f);
}

static std::string readText(const char* path) {
    std::string out;
    FILE* f = fopen(path, "rb");
    if (!f) return out;
    char buf[512];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return out;
}

static Config load() {
    bool created = false;
    return loadConfig(created);
}

int run_store() {
    check::reset();
    check::section("config.json - first launch");
    {
        remove(CONFIG_PATH);
        bool created = false;
        Config c = loadConfig(created);
        std::string onDisk = readText(CONFIG_PATH);
        is("template written", created && !onDisk.empty(), onDisk);
        is("defaults: auto model, notice not yet accepted",
           c.model == "auto" && !c.noticeAccepted && !c.dirty, c.model);
        is("language detected (stub -> en)", c.language == "en", c.language);
        is("template has no token field", onDisk.find("token") == std::string::npos, onDisk);
        bool again = true;
        Config c2 = loadConfig(again);
        is("second launch reads it back, no rewrite", !again && c2.model == "auto" && !c2.dirty);
    }

    check::section("config.json - upgrading a 1.x config");
    // The exact shape 1.0.1 wrote, token included.
    writeConfig("{\n  \"puter_token\": \"eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJ4In0.c2lnbmF0dXJl\",\n"
                "  \"model\": \"claude-haiku-4-5\",\n"
                "  \"image_driver\": \"openai-image-generation\",\n"
                "  \"image_model\": \"\",\n"
                "  \"language\": \"ja\"\n}\n");
    {
        Config c = load();
        is("loads, language kept", c.language == "ja", c.language);
        is("Puter model reset to auto", c.model == "auto", c.model);
        is("flagged for an immediate rewrite", c.dirty);
        is("notice still to be shown", !c.noticeAccepted);
        is("rewrite succeeds", saveConfig(c));
        std::string onDisk = readText(CONFIG_PATH);
        is("token gone from the file", onDisk.find("puter_token") == std::string::npos
                                       && onDisk.find("eyJ") == std::string::npos, onDisk);
        is("image engine fields gone", onDisk.find("image_") == std::string::npos, onDisk);
        Config r = load();
        is("rewritten file is clean (no further rewrite)", !r.dirty && r.language == "ja" && r.model == "auto");
    }
    writeConfig(R"({"puter_token":"PASTE_YOUR_TOKEN_HERE","model":"gpt-5.4-nano","language":"fr"})");
    {
        Config c = load();
        is("1.x template placeholder: also dropped", c.dirty && c.model == "auto" && c.language == "fr");
    }

    check::section("config.json - model validation");
    writeConfig(R"({"model":"nvidia/nemotron-3.5-super-vl:free","language":"en","notice_accepted":true})");
    {
        Config c = load();
        is("Kilo-shaped ID kept until the catalog is known",
           c.model == "nvidia/nemotron-3.5-super-vl:free" && !c.dirty, c.model);
        Config k = c;
        is("still free -> kept",
           !resetUnknownModel(k, {"kilo-auto/free", "nvidia/nemotron-3.5-super-vl:free"})
           && k.model == c.model);
        Config u = c;
        is("no longer free -> auto",
           resetUnknownModel(u, {"kilo-auto/free", "openrouter/free"}) && u.model == "auto", u.model);
        Config e = c;
        is("catalog unknown (empty) -> unchanged", !resetUnknownModel(e, {}) && e.model == c.model);
        Config a; a.model = "auto";
        is("auto is never reset", !resetUnknownModel(a, {"kilo-auto/free"}) && a.model == "auto");
    }
    is("anthropic/claude-sonnet-5 is ID-shaped", isPlausibleModelId("anthropic/claude-sonnet-5"));
    is("claude-sonnet-5 is not", !isPlausibleModelId("claude-sonnet-5"));
    is("auto is", isPlausibleModelId("auto"));

    check::section("config.json - reading and writing");
    writeConfig("{}");
    {
        Config c = load();
        is("empty config -> defaults",
           c.model == Config{}.model && c.language == Config{}.language && !c.noticeAccepted);
    }
    writeConfig(R"({"model":"auto","notice_accepted":"true"})");
    is("a quoted \"true\" is not a bool", !load().noticeAccepted);
    writeConfig(R"({"model":"auto", "notice_accepted" : true , "language":"de"})");
    is("spaced-out bool still read", load().noticeAccepted);
    {
        Config w;
        w.model = "openrouter/free";
        w.language = "vi";
        w.noticeAccepted = true;
        saveConfig(w);
        Config r = load();
        is("saveConfig -> loadConfig round-trip",
           r.model == w.model && r.language == w.language && r.noticeAccepted && !r.dirty);
        w.noticeAccepted = false;
        saveConfig(w);
        is("notice flag written as false too", !load().noticeAccepted);
    }

    check::section("config.json - theme");
    writeConfig(R"({"model":"auto"})");
    is("missing theme -> follow the console", load().theme == "system");
    writeConfig(R"({"model":"auto","theme":"neon"})");
    is("unknown theme -> follow the console", load().theme == "system");
    writeConfig(R"({"model":"auto","theme":"light"})");
    is("light kept", load().theme == "light");
    {
        Config w;
        w.theme = "dark";
        saveConfig(w);
        Config r = load();
        is("theme round-trip", r.theme == "dark" && !r.dirty, r.theme);
    }

    check::section(".cnx history - round-trip");
    {
        std::vector<Conversation> in;
        Conversation a;
        a.id = "id-1";
        a.title = "Title\twith a tab";
        a.created = "2026-01-01 10:00";
        a.updated = "2026-01-02 11:00";
        a.messages.push_back({"user", "hello\twith\ttabs", "2026-01-01 10:00", "", "", 0});
        a.messages.push_back({"assistant", "line1\nline2\nline3", "2026-01-01 10:01", "", "", 0});
        a.messages.push_back({"user", "\xc3\xa9t\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e \xf0\x9f\x8e\xae",
                              "2026-01-01 10:02", "", "", 0});
        // An assistant turn carrying only a generated image: no text at all.
        a.messages.push_back({"assistant", "", "2026-01-01 10:03", "/images/img_1.png", "", 0});
        a.messages.push_back({"error", "network error", "2026-01-01 10:04", "", "", 0});
        Conversation b;
        b.id = "id-2";
        b.title = "Empty";
        b.created = "2026-02-01 09:00";
        b.updated = "2026-02-01 09:00";
        in.push_back(a);
        in.push_back(b);

        is("saveConversations writes", saveConversations(in));
        std::vector<Conversation> out = loadConversations();
        is("conversation count", out.size() == in.size(), std::to_string(out.size()));

        bool same = out.size() == in.size();
        for (size_t i = 0; i < in.size() && same; ++i) {
            same = out[i].id == in[i].id && out[i].title == in[i].title
                && out[i].created == in[i].created && out[i].updated == in[i].updated
                && out[i].messages.size() == in[i].messages.size();
            for (size_t j = 0; j < in[i].messages.size() && same; ++j)
                same = out[i].messages[j].role == in[i].messages[j].role
                    && out[i].messages[j].text == in[i].messages[j].text
                    && out[i].messages[j].timestamp == in[i].messages[j].timestamp
                    && out[i].messages[j].imagePath == in[i].messages[j].imagePath;
        }
        is("content identical (tabs, newlines, UTF-8, emoji, image, error)", same);
        is("message-less conversation preserved", out.size() == 2 && out[1].messages.empty());
    }

    check::section(".cnx history - damaged files");
    {
        // Power cut during the atomic swap: only the .tmp survives.
        std::string tmp = std::string(HISTORY_PATH) + ".tmp";
        remove(tmp.c_str());
        rename(HISTORY_PATH, tmp.c_str());
        std::vector<Conversation> out = loadConversations();
        is("recovers from .tmp when the main file is gone", out.size() == 2, std::to_string(out.size()));
        rename(tmp.c_str(), HISTORY_PATH);
    }
    {
        // Truncated mid-conversation: no terminating "E" record.
        FILE* f = fopen(HISTORY_PATH, "wb");
        fputs("CHATBOTNX2\nC\tid-x\tTitle\t2026-01-01\t2026-01-01\nM\tuser\t2026\thi\t\n", f);
        fclose(f);
        loadConversations();
        is("truncated file: no crash", true);
    }
    {
        FILE* f = fopen(HISTORY_PATH, "wb");
        fputs("this is not a history file\xff\xfe\n", f);
        fclose(f);
        is("corrupt file rejected", loadConversations().empty());
    }

    return check::report("store");
}
