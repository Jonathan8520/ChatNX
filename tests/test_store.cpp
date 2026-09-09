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

static Config load() {
    bool created = false;
    return loadConfig(created);
}

int run_store() {
    check::reset();
    check::section("config.json - migrating away from dead image drivers");
    // These three are broken on Puter's side. A config still naming one would
    // fail every image request, so loadConfig must move it to the default.
    for (const char* dead : {"cloudflare-image-generation", "together-image-generation",
                             "replicate-image-generation"}) {
        writeConfig(std::string("{\"image_driver\":\"") + dead + "\"}");
        Config c = load();
        is((std::string(dead) + " -> default").c_str(),
           c.imageDriver == "openai-image-generation" && c.imageModel.empty(), c.imageDriver);
    }

    check::section("config.json - (driver, model) must stay coherent");
    // Puter routes on the model and ignores the driver, so a mismatched pair
    // would silently run and bill an engine other than the one the UI names.
    writeConfig(R"({"image_driver":"gemini-image-generation","image_model":"gpt-image-1"})");
    {
        Config c = load();
        is("mismatched pair -> stray model dropped",
           c.imageDriver == "gemini-image-generation" && c.imageModel.empty(), c.imageModel);
    }
    writeConfig(R"({"image_driver":"openai-image-generation","image_model":"gpt-image-1"})");
    {
        Config c = load();
        is("valid pair (OpenAI HD) kept",
           c.imageDriver == "openai-image-generation" && c.imageModel == "gpt-image-1", c.imageModel);
    }
    writeConfig(R"({"image_driver":"openai-image-generation","image_model":""})");
    {
        Config c = load();
        is("valid pair (OpenAI mini) kept",
           c.imageDriver == "openai-image-generation" && c.imageModel.empty());
    }
    // A hand-typed driver is a deliberate power-user choice: leave it alone.
    writeConfig(R"({"image_driver":"some-custom-driver","image_model":"custom-model"})");
    {
        Config c = load();
        is("custom driver left untouched",
           c.imageDriver == "some-custom-driver" && c.imageModel == "custom-model", c.imageModel);
    }

    check::section("config.json - reading and writing");
    writeConfig(R"({"puter_token":"PASTE_YOUR_TOKEN_HERE","model":"claude-sonnet-5","language":"ja"})");
    {
        Config c = load();
        is("token placeholder cleared", c.token.empty());
        is("model and language read back", c.model == "claude-sonnet-5" && c.language == "ja");
    }
    writeConfig("{}");
    {
        Config c = load();
        is("empty config -> defaults",
           c.model == Config{}.model && c.language == Config{}.language
           && c.imageDriver == "openai-image-generation");
    }
    {
        Config w;
        w.token = "eyJhbGciOi.JIUzI1NiIs.a_signature_long_enough";
        w.model = "claude-fable-5";
        w.language = "vi";
        w.imageDriver = "openai-image-generation";
        w.imageModel = "gpt-image-1";
        saveConfig(w);
        Config r = load();
        is("saveConfig -> loadConfig round-trip",
           r.token == w.token && r.model == w.model && r.language == w.language
           && r.imageDriver == w.imageDriver && r.imageModel == w.imageModel);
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
