#include "store.h"
#include "constants.h"
#include "i18n.h"
#include "json.h"
#include "util.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

void migrateLegacyConfig() {
    struct stat st{};
    if (stat(CONFIG_DIR, &st) == 0) return;         // new location already present
    if (stat(LEGACY_CONFIG_DIR, &st) != 0) return;  // nothing to migrate
    mkdir("sdmc:/config", 0777);
    rename(LEGACY_CONFIG_DIR, CONFIG_DIR);           // keep the user's token + history
}

bool saveConversations(const std::vector<Conversation>& conversations) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    mkdir((std::string(CONFIG_DIR) + "/images").c_str(), 0777);

    // Write to a sibling temp file and swap it in, so a crash or power loss
    // mid-write can never truncate the real history: the old file stays intact
    // until the new one is fully written. loadConversations() knows to fall back
    // to the temp file if a crash struck during the swap.
    std::string tmpPath = std::string(HISTORY_PATH) + ".tmp";
    FILE* f = fopen(tmpPath.c_str(), "wb");
    if (!f) return false;
    fputs("CHATBOTNX2\n", f);
    for (const Conversation& c : conversations) {
        fprintf(f, "C\t%s\t%s\t%s\t%s\n", storageEscape(c.id).c_str(),
                storageEscape(c.title).c_str(), storageEscape(c.created).c_str(),
                storageEscape(c.updated).c_str());
        for (const Message& m : c.messages)
            fprintf(f, "M\t%s\t%s\t%s\t%s\n", storageEscape(m.role).c_str(),
                    storageEscape(m.timestamp).c_str(), storageEscape(m.text).c_str(),
                    storageEscape(m.imagePath).c_str());
        fputs("E\n", f);
    }
    bool ok = (fflush(f) == 0) && (ferror(f) == 0);
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmpPath.c_str()); return false; }

    // fsdev's rename won't clobber an existing file, so drop the old one first.
    remove(HISTORY_PATH);
    if (rename(tmpPath.c_str(), HISTORY_PATH) != 0) { remove(tmpPath.c_str()); return false; }
    return true;
}

std::vector<Conversation> loadConversations() {
    std::vector<Conversation> out;
    FILE* f = fopen(HISTORY_PATH, "rb");
    if (!f) {
        // A crash during the save swap can leave only the completed temp file.
        std::string tmpPath = std::string(HISTORY_PATH) + ".tmp";
        f = fopen(tmpPath.c_str(), "rb");
        if (!f) return out;
    }
    Conversation current;
    bool active = false;
    readLineFromFile(f);  // version header
    while (!feof(f)) {
        std::string line = readLineFromFile(f);
        if (line.empty() && feof(f)) break;
        std::vector<std::string> p = splitTabs(line);
        if (p.size() >= 5 && p[0] == "C") {
            current = Conversation{};
            current.id = storageUnescape(p[1]); current.title = storageUnescape(p[2]);
            current.created = storageUnescape(p[3]); current.updated = storageUnescape(p[4]);
            active = true;
        } else if (active && p.size() >= 4 && p[0] == "M") {
            std::string role = storageUnescape(p[1]);
            std::string timestamp = storageUnescape(p[2]);
            std::string text = storageUnescape(p[3]);
            std::string imgPath = (p.size() >= 5) ? storageUnescape(p[4]) : "";
            current.messages.push_back({role, text, timestamp, imgPath});
        } else if (active && p[0] == "E") {
            out.push_back(current); active = false;
        }
    }
    if (active) out.push_back(current);
    fclose(f);
    return out;
}

static bool writeConfigTemplate() {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    // First launch: open in the console's own language rather than the
    // developer's. Unsupported or undetectable -> English.
    std::string tpl =
        std::string("{\n")
        + "  \"puter_token\": \"PASTE_YOUR_TOKEN_HERE\",\n"
        + "  \"model\": \"claude-haiku-4-5\",\n"
        + "  \"image_driver\": \"openai-image-generation\",\n"
        + "  \"image_model\": \"\",\n"
        + "  \"language\": \"" + detectSystemLanguage() + "\"\n"
        + "}\n";
    fwrite(tpl.data(), 1, tpl.size(), f);
    fclose(f);
    return true;
}

Config loadConfig(bool& created) {
    created = false;
    std::string json = readFile(CONFIG_PATH);
    if (json.empty()) {
        // readFile() also returns empty when the file is there but unreadable (a
        // transient SD error). Only lay down the template when the config is
        // genuinely absent -- otherwise we would wipe the user's saved token.
        struct stat st{};
        if (stat(CONFIG_PATH, &st) == 0 && st.st_size > 0) return Config{};
        created = writeConfigTemplate();
        json = readFile(CONFIG_PATH);
    }
    Config cfg;
    cfg.token = jsonStringValue(json, "puter_token");
    std::string model = jsonStringValue(json, "model");
    std::string language = jsonStringValue(json, "language");
    std::string imageDriver = jsonStringValue(json, "image_driver");
    std::string imageModel = jsonStringValue(json, "image_model");
    if (!model.empty()) cfg.model = model;
    if (!language.empty()) cfg.language = language;
    if (!imageDriver.empty()) { cfg.imageDriver = imageDriver; cfg.imageModel = imageModel; }
    // Migration: configs written before 1.0.1 may point at an image driver that
    // Puter has since broken server-side (they were the defaults or the eco picks).
    // Leaving one in place means every image request fails, so fall back to the
    // default engine rather than stranding the user on a dead driver.
    for (const char* dead : {"cloudflare-image-generation", "together-image-generation",
                             "replicate-image-generation"})
        if (cfg.imageDriver == dead) { cfg.imageDriver = Config{}.imageDriver; cfg.imageModel.clear(); }

    // A hand-edited config can pair a built-in driver with a model belonging to a
    // different one. Puter does NOT reject that: it routes on the model and ignores
    // the driver (verified — a "gemini" driver with model gpt-image-1 bills OpenAI's
    // rate), so the user would silently run and pay for an engine other than the one
    // the Options screen names. Drop the stray model so the two agree again. Only
    // built-in drivers are policed: an unknown driver is a deliberate power-user
    // choice, and its model is left exactly as written.
    bool builtIn = false, knownPair = false;
    for (const auto& e : IMAGE_ENGINES) {
        if (cfg.imageDriver == e.driver) builtIn = true;
        if (cfg.imageDriver == e.driver && cfg.imageModel == e.model) knownPair = true;
    }
    if (builtIn && !knownPair) cfg.imageModel.clear();
    if (cfg.token == "PASTE_YOUR_TOKEN_HERE") cfg.token.clear();
    return cfg;
}

bool saveConfig(const Config& cfg) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    std::string json = "{\n  \"puter_token\": \"" + jsonEscape(cfg.token)
        + "\",\n  \"model\": \"" + jsonEscape(cfg.model)
        + "\",\n  \"image_driver\": \"" + jsonEscape(cfg.imageDriver)
        + "\",\n  \"image_model\": \"" + jsonEscape(cfg.imageModel)
        + "\",\n  \"language\": \"" + jsonEscape(cfg.language) + "\"\n}\n";
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    fclose(f);
    return ok;
}

std::string saveGeneratedImage(const std::vector<unsigned char>& bytes) {
    if (bytes.size() < 8) return {};
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    std::string dir = std::string(CONFIG_DIR) + "/images";
    mkdir(dir.c_str(), 0777);
    std::string path = dir + "/img_" + newId() + ".png";
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return {};
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    fclose(f);
    return ok ? path : std::string();
}

void updateSelectionToCurrent(AppState& state) {
    for (size_t i = 0; i < state.conversations.size(); ++i) {
        if (state.conversations[i].id == state.conversationId) {
            state.conversationSelection = (int)i;
            return;
        }
    }
}

void storeCurrentConversation(AppState& state) {
    if (state.conversationId.empty() || state.messages.empty()) return;
    auto it = std::find_if(state.conversations.begin(), state.conversations.end(),
        [&](const Conversation& c) { return c.id == state.conversationId; });

    if (it != state.conversations.end()) {
        // Si aucun message n'a été ajouté, on ne met pas à jour le timestamp et on ne change pas l'ordre.
        if (it->messages.size() == state.messages.size()) {
            it->title = state.conversationTitle;
            saveConversations(state.conversations);
            updateSelectionToCurrent(state);
            return;
        }
    }

    std::string updated = nowText();
    Conversation snapshot{state.conversationId, state.conversationTitle,
        state.conversationCreated, updated, state.messages};
    if (it == state.conversations.end()) {
        state.conversations.insert(state.conversations.begin(), snapshot);
    } else {
        *it = snapshot;
        std::rotate(state.conversations.begin(), it, it + 1);
    }
    saveConversations(state.conversations);
    updateSelectionToCurrent(state);
}

void deliverToConversation(AppState& state, const std::string& convId, const Message& reply) {
    auto it = std::find_if(state.conversations.begin(), state.conversations.end(),
        [&](const Conversation& c) { return c.id == convId; });
    if (it == state.conversations.end()) return;   // conversation deleted meanwhile: drop
    it->messages.push_back(reply);
    it->updated = nowText();
    saveConversations(state.conversations);
}

void beginConversation(AppState& state) {
    storeCurrentConversation(state);
    state.messages.clear();
    state.conversationId = newId();
    state.conversationTitle = uiText(state.config, "new_conversation");
    state.conversationCreated = nowText();
    state.scrollOffset = 0;
    state.scrollVelocity = 0; state.scrollResidue = 0;
    state.selectedImageMessage = -1;
    state.imageViewerPath.clear();
    state.conversationSelection = 0;
}

void loadConversation(AppState& state, int index) {
    if (index < 0 || index >= (int)state.conversations.size()) return;
    const Conversation target = state.conversations[index];
    storeCurrentConversation(state);
    state.conversationId = target.id;
    state.conversationTitle = target.title;
    state.conversationCreated = target.created;
    state.messages = target.messages;
    state.scrollOffset = 1000000;
    state.scrollVelocity = 0; state.scrollResidue = 0;
    state.selectedImageMessage = -1;
    state.imageViewerPath.clear();
    updateSelectionToCurrent(state);
}
