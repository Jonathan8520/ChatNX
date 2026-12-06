#include "store.h"
#include "catalog.h"
#include "imagegen.h"
#include "constants.h"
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
    rename(LEGACY_CONFIG_DIR, CONFIG_DIR);           // keep the user's settings + history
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

// The whole config.json, as saveConfig writes it. Kept in one place so the
// first-launch template and a normal save can never drift apart.
static std::string configJson(const Config& cfg) {
    return "{\n  \"model\": \"" + jsonEscape(cfg.model)
        + "\",\n  \"language\": \"" + jsonEscape(cfg.language)
        + "\",\n  \"theme\": \"" + jsonEscape(cfg.theme)
        + "\",\n  \"notice_accepted\": " + (cfg.noticeAccepted ? "true" : "false")
        + "\n}\n";
}

static bool writeConfigFile(const Config& cfg) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    std::string json = configJson(cfg);
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    if (fclose(f) != 0) ok = false;
    return ok;
}

bool isPlausibleModelId(const std::string& model) {
    // Every Kilo model ID is "provider/name" (kilo-auto/free, openrouter/free,
    // nvidia/nemotron-...:free). 1.x stored bare Puter IDs such as
    // "claude-haiku-4-5" or "gpt-5.4-nano": none of them has a slash.
    return model == MODEL_AUTO || model.find('/') != std::string::npos;
}

Config loadConfig(bool& created) {
    created = false;
    std::string json = readFile(CONFIG_PATH);
    if (json.empty()) {
        // readFile() also returns empty when the file is there but unreadable (a
        // transient SD error). Only lay down the template when the config is
        // genuinely absent -- otherwise we would overwrite the user's settings.
        struct stat st{};
        if (stat(CONFIG_PATH, &st) == 0 && st.st_size > 0) return Config{};
        // First launch: open in the console's own language rather than the
        // developer's. Unsupported or undetectable -> English.
        Config fresh;
        fresh.language = detectSystemLanguage();
        created = writeConfigFile(fresh);
        return fresh;
    }
    Config cfg;
    std::string model = jsonStringValue(json, "model");
    std::string language = jsonStringValue(json, "language");
    if (!model.empty()) cfg.model = model;
    if (!language.empty()) cfg.language = language;
    std::string theme = jsonStringValue(json, "theme");
    if (theme == "light" || theme == "dark") cfg.theme = theme;   // anything else: follow the console
    cfg.noticeAccepted = jsonBoolValue(json, "notice_accepted", false);

    // 1.x configs carry a Puter token and an image engine. 2.0.0 needs neither,
    // and the token is a credential: flag the config so the main thread rewrites
    // it at once and the token leaves the SD card.
    for (const char* legacy : {"puter_token", "image_driver", "image_model"})
        if (json.find(std::string("\"") + legacy + "\"") != std::string::npos) cfg.dirty = true;

    // A 1.x model ID means nothing to Kilo (and would be a paid model there if
    // it existed): back to Auto. A slash-shaped ID survives until the catalog
    // is known, where resetUnknownModel() checks it against the free list.
    if (!isPlausibleModelId(cfg.model)) { cfg.model = MODEL_AUTO; cfg.dirty = true; }
    return cfg;
}

bool resetUnknownModel(Config& cfg, const std::vector<std::string>& freeIds) {
    if (cfg.model == MODEL_AUTO || freeIds.empty()) return false;   // nothing to check against
    for (const std::string& id : freeIds)
        if (id == cfg.model) return false;
    cfg.model = MODEL_AUTO;
    return true;
}

bool saveConfig(const Config& cfg) {
    return writeConfigFile(cfg);
}

ModelCatalog loadModelCache() {
    ModelCatalog catalog;
    std::string json = readFile(MODELS_CACHE_PATH);
    // A torn or damaged cache is no worse than none: the fallbacks apply and
    // the next successful download replaces it.
    if (json.empty() || !parseModelCatalog(json, catalog)) return ModelCatalog{};
    return catalog;
}

bool saveModelCache(const ModelCatalog& catalog) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(MODELS_CACHE_PATH, "wb");
    if (!f) return false;
    std::string json = catalogCacheJson(catalog);
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    if (fclose(f) != 0) ok = false;
    return ok;
}

std::string saveGeneratedImage(const std::vector<unsigned char>& bytes) {
    if (bytes.size() < 8) return {};
    // The bytes name the file: Pollinations sends JPEG, and a .png holding JPEG
    // data is a trap for anything that trusts the extension.
    std::string ext = extensionForImageBytes(std::string(bytes.begin(), bytes.begin() + 8));
    if (ext.empty()) return {};
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    std::string dir = std::string(CONFIG_DIR) + "/images";
    mkdir(dir.c_str(), 0777);
    std::string path = dir + "/img_" + newId() + ext;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return {};
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (fclose(f) != 0) ok = false;   // the buffered tail can fail here (card full)
    if (!ok) { remove(path.c_str()); return {}; }   // never keep a truncated picture
    return path;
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
    state.conversationTitle.clear();   // drawn as "New conversation" in the current language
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
