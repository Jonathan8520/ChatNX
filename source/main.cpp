#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>

static const char* CONFIG_DIR  = "sdmc:/config/chatbotNX";
static const char* CONFIG_PATH = "sdmc:/config/chatbotNX/config.json";
static const char* HISTORY_PATH = "sdmc:/config/chatbotNX/conversations.cnx";
static const char* API_URL = "https://api.puter.com/puterai/openai/v1/chat/completions";
static const char* USAGE_URL = "https://api.puter.com/metering/usage";
static const char* MODELS[] = {
    "gpt-5.4-nano", "gpt-5-nano", "gpt-5-mini",
    "claude-haiku-4-5", "claude-sonnet-4-6", "gemini-2.5-flash", "deepseek-chat"
};
static const int MODEL_COUNT = sizeof(MODELS) / sizeof(MODELS[0]);
struct LanguageChoice { const char* code; const char* name; };
static const LanguageChoice LANGUAGES[] = {
    {"fr", "Français"}, {"en", "English"}, {"es", "Español"}, {"de", "Deutsch"},
    {"it", "Italiano"}, {"pt", "Português"}, {"nl", "Nederlands"}, {"tr", "Türkçe"},
    {"pl", "Polski"}, {"ru", "Русский"}, {"uk", "Українська"}, {"cs", "Čeština"},
    {"ro", "Română"}, {"el", "Ελληνικά"}, {"ar", "العربية"}, {"he", "עברית"},
    {"hi", "हिन्दी"}, {"id", "Bahasa Indonesia"}, {"vi", "Tiếng Việt"}, {"th", "ไทย"},
    {"zh-CN", "简体中文"}, {"zh-TW", "繁體中文"}, {"ja", "日本語"}, {"ko", "한국어"},
    {"sv", "Svenska"}, {"no", "Norsk"}, {"da", "Dansk"}, {"fi", "Suomi"}
};
static const int LANGUAGE_COUNT = sizeof(LANGUAGES) / sizeof(LANGUAGES[0]);

struct Config {
    std::string token;
    std::string model = "gpt-5.4-nano";
    std::string language = "fr";
};

static const char* uiChoice(const Config& cfg, const char* en, const char* fr, const char* es,
                            const char* de, const char* it, const char* pt, const char* tr, const char* nl) {
    if (cfg.language == "fr") return fr;
    if (cfg.language == "es") return es;
    if (cfg.language == "de") return de;
    if (cfg.language == "it") return it;
    if (cfg.language == "pt") return pt;
    if (cfg.language == "tr") return tr;
    if (cfg.language == "nl") return nl;
    return en;
}

static const char* uiText(const Config& cfg, const char* key) {
    bool fr = cfg.language == "fr";
    if (!strcmp(key, "ready")) return uiChoice(cfg,"READY","PRÊT","LISTO","BEREIT","PRONTO","PRONTO","HAZIR","GEREED");
    if (!strcmp(key, "thinking")) return uiChoice(cfg,"THINKING...","RÉFLEXION...","PENSANDO...","DENKT NACH...","RIFLESSIONE...","PENSANDO...","DÜŞÜNÜYOR...","DENKT NA...");
    if (!strcmp(key, "welcome")) return uiChoice(cfg,"Welcome to ChatbotNX","Bienvenue sur ChatbotNX","Bienvenido a ChatbotNX","Willkommen bei ChatbotNX","Benvenuto su ChatbotNX","Bem-vindo ao ChatbotNX","ChatbotNX'e hoş geldiniz","Welkom bij ChatbotNX");
    if (!strcmp(key, "start")) return uiChoice(cfg,"Press A to start a conversation.","Appuyez sur A pour commencer une conversation.","Pulsa A para iniciar una conversación.","Drücke A, um ein Gespräch zu beginnen.","Premi A per iniziare una conversazione.","Prima A para iniciar uma conversa.","Sohbet başlatmak için A'ya basın.","Druk op A om een gesprek te starten.");
    if (!strcmp(key, "write")) return uiChoice(cfg,"A  Write","A  Écrire","A  Escribir","A  Schreiben","A  Scrivi","A  Escrever","A  Yaz","A  Schrijven");
    if (!strcmp(key, "new")) return uiChoice(cfg,"X  New","X  Nouveau","X  Nuevo","X  Neu","X  Nuovo","X  Novo","X  Yeni","X  Nieuw");
    if (!strcmp(key, "conversations")) return fr ? "-  Conversations" : "-  Conversations";
    if (!strcmp(key, "scroll")) return uiChoice(cfg,"Up/Down  Scroll","Haut/Bas  Défiler","Arriba/Abajo  Desplazar","Hoch/Runter  Scrollen","Su/Giù  Scorri","Cima/Baixo  Rolar","Yukarı/Aşağı  Kaydır","Omhoog/Omlaag  Scrollen");
    if (!strcmp(key, "options")) return uiChoice(cfg,"Options","Options","Opciones","Optionen","Opzioni","Opções","Seçenekler","Opties");
    if (!strcmp(key, "back")) return uiChoice(cfg,"B  Back","B  Retour","B  Volver","B  Zurück","B  Indietro","B  Voltar","B  Geri","B  Terug");
    if (!strcmp(key, "model")) return uiChoice(cfg,"AI model","Modèle IA","Modelo de IA","KI-Modell","Modello IA","Modelo de IA","Yapay zekâ modeli","AI-model");
    if (!strcmp(key, "language")) return uiChoice(cfg,"Language","Langue","Idioma","Sprache","Lingua","Idioma","Dil","Taal");
    if (!strcmp(key, "usage")) return uiChoice(cfg,"Usage and quota","Usage et quota","Uso y cuota","Nutzung und Kontingent","Utilizzo e quota","Uso e cota","Kullanım ve kota","Gebruik en quotum");
    if (!strcmp(key, "token")) return uiChoice(cfg,"Change Puter token","Modifier le jeton Puter","Cambiar token de Puter","Puter-Token ändern","Cambia token Puter","Alterar token Puter","Puter jetonunu değiştir","Puter-token wijzigen");
    if (!strcmp(key, "analyze")) return uiChoice(cfg,"Analyze latest screenshot","Analyser la dernière capture","Analizar última captura","Letzten Screenshot analysieren","Analizza ultima schermata","Analisar última captura","Son ekran görüntüsünü analiz et","Laatste screenshot analyseren");
    if (!strcmp(key, "quit")) return uiChoice(cfg,"Quit ChatbotNX","Quitter ChatbotNX","Salir de ChatbotNX","ChatbotNX beenden","Esci da ChatbotNX","Sair do ChatbotNX","ChatbotNX'ten çık","ChatbotNX afsluiten");
    if (!strcmp(key, "choose_model")) return fr ? "Choisir le modèle IA" : "Choose AI model";
    if (!strcmp(key, "model_note")) return fr ? "Le coût et les capacités varient selon le modèle." : "Cost and capabilities vary by model.";
    if (!strcmp(key, "choose")) return fr ? "A Choisir     B Retour" : "A Select     B Back";
    if (!strcmp(key, "response_language")) return fr ? "Langue des réponses" : "Response language";
    if (!strcmp(key, "languages_available")) return fr ? "28 langues disponibles" : "28 languages available";
    if (!strcmp(key, "usage_title")) return fr ? "Usage ChatbotNX" : "ChatbotNX usage";
    if (!strcmp(key, "refresh")) return fr ? "A Actualiser" : "A Refresh";
    if (!strcmp(key, "saved_conversations")) return fr ? "Conversations sauvegardées" : "Saved conversations";
    if (!strcmp(key, "none_saved")) return fr ? "Aucune conversation sauvegardée" : "No saved conversations";
    if (!strcmp(key, "manage_conversation")) return fr ? "Gérer la conversation" : "Manage conversation";
    if (!strcmp(key, "rename")) return fr ? "Renommer" : "Rename";
    if (!strcmp(key, "delete")) return fr ? "Supprimer" : "Delete";
    return key;
}

struct Message {
    std::string role;
    std::string text;
    std::string timestamp;
};

struct Conversation {
    std::string id;
    std::string title;
    std::string created;
    std::string updated;
    std::vector<Message> messages;
};

enum class Screen { Chat, Options, Conversations, ConversationActions, Models, Languages, Usage };

struct AppState {
    Config config;
    std::vector<Message> messages;
    std::vector<Conversation> conversations;
    std::string conversationId;
    std::string conversationTitle = "Nouvelle conversation";
    std::string conversationCreated;
    Screen screen = Screen::Chat;
    int menuSelection = 0;
    int conversationSelection = 0;
    int modelSelection = 0;
    int languageSelection = 0;
    unsigned long requestCount = 0;
    unsigned long estimatedTokens = 0;
    double quotaAllowance = 0;
    double quotaRemaining = 0;
    bool quotaLoaded = false;
    std::string quotaError;
    bool touchActive = false;
    float lastTouchY = 0;
    int repeatDirection = 0;
    Uint32 repeatAt = 0;
    std::atomic<bool> busy{false};
    std::mutex resultMutex;
    bool resultReady = false;
    std::string resultText;
    bool resultError = false;
    std::string status;
    int scrollOffset = 0;
};

static bool repeatNavigation(AppState& state, u64 down, u64 held, u64 mask, int direction) {
    Uint32 now = SDL_GetTicks();
    if (down & mask) {
        state.repeatDirection = direction;
        state.repeatAt = now + 360;
        return true;
    }
    if ((held & mask) && state.repeatDirection == direction && now >= state.repeatAt) {
        state.repeatAt = now + 90;
        return true;
    }
    return false;
}

static std::string nowText() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char out[32];
    std::strftime(out, sizeof(out), "%Y-%m-%d %H:%M", &tm);
    return out;
}

static std::string newId() {
    static unsigned counter = 0;
    return std::to_string((unsigned long long)std::time(nullptr)) + "-" + std::to_string(++counter);
}

static std::string storageEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

static std::string storageUnescape(const std::string& value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 >= value.size()) { out += value[i]; continue; }
        char c = value[++i];
        if (c == 'n') out += '\n';
        else if (c == 'r') out += '\r';
        else if (c == 't') out += '\t';
        else out += c;
    }
    return out;
}

static std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t end = line.find('\t', start);
        out.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

static bool saveConversations(const std::vector<Conversation>& conversations) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(HISTORY_PATH, "wb");
    if (!f) return false;
    fputs("CHATBOTNX2\n", f);
    for (const Conversation& c : conversations) {
        fprintf(f, "C\t%s\t%s\t%s\t%s\n", storageEscape(c.id).c_str(),
                storageEscape(c.title).c_str(), storageEscape(c.created).c_str(),
                storageEscape(c.updated).c_str());
        for (const Message& m : c.messages)
            fprintf(f, "M\t%s\t%s\t%s\n", storageEscape(m.role).c_str(),
                    storageEscape(m.timestamp).c_str(), storageEscape(m.text).c_str());
        fputs("E\n", f);
    }
    fclose(f);
    return true;
}

static std::vector<Conversation> loadConversations() {
    std::vector<Conversation> out;
    FILE* f = fopen(HISTORY_PATH, "rb");
    if (!f) return out;
    char buffer[8192];
    Conversation current;
    bool active = false;
    while (fgets(buffer, sizeof(buffer), f)) {
        std::string line(buffer);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        std::vector<std::string> p = splitTabs(line);
        if (p.size() >= 5 && p[0] == "C") {
            current = Conversation{};
            current.id = storageUnescape(p[1]); current.title = storageUnescape(p[2]);
            current.created = storageUnescape(p[3]); current.updated = storageUnescape(p[4]);
            active = true;
        } else if (active && p.size() >= 4 && p[0] == "M") {
            current.messages.push_back({storageUnescape(p[1]), storageUnescape(p[3]), storageUnescape(p[2])});
        } else if (active && p[0] == "E") {
            out.push_back(current); active = false;
        }
    }
    if (active) out.push_back(current);
    fclose(f);
    return out;
}

static std::string readFile(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string out;
    if (size > 0) {
        out.resize((size_t)size);
        fread(&out[0], 1, out.size(), f);
    }
    fclose(f);
    return out;
}

static std::string jsonStringValue(const std::string& json, const char* key) {
    std::string marker = std::string("\"") + key + "\"";
    size_t pos = json.find(marker);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + marker.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    std::string value;
    bool escape = false;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        char c = json[i];
        if (escape) {
            switch (c) {
                case 'n': value += '\n'; break;
                case 'r': value += '\r'; break;
                case 't': value += '\t'; break;
                case '"': value += '"'; break;
                case '\\': value += '\\'; break;
                default: value += c; break;
            }
            escape = false;
        } else if (c == '\\') {
            escape = true;
        } else if (c == '"') {
            return value;
        } else {
            value += c;
        }
    }
    return {};
}

static bool writeConfigTemplate() {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    const char* tpl =
        "{\n"
        "  \"puter_token\": \"COLLEZ_VOTRE_JETON_ICI\",\n"
        "  \"model\": \"gpt-5.4-nano\",\n"
        "  \"language\": \"fr\"\n"
        "}\n";
    fwrite(tpl, 1, strlen(tpl), f);
    fclose(f);
    return true;
}

static Config loadConfig(bool& created) {
    created = false;
    std::string json = readFile(CONFIG_PATH);
    if (json.empty()) {
        created = writeConfigTemplate();
        json = readFile(CONFIG_PATH);
    }
    Config cfg;
    cfg.token = jsonStringValue(json, "puter_token");
    std::string model = jsonStringValue(json, "model");
    std::string language = jsonStringValue(json, "language");
    if (!model.empty()) cfg.model = model;
    if (!language.empty()) cfg.language = language;
    if (cfg.token == "COLLEZ_VOTRE_JETON_ICI") cfg.token.clear();
    return cfg;
}

static void storeCurrentConversation(AppState& state) {
    if (state.conversationId.empty() || state.messages.empty()) return;
    std::string updated = nowText();
    auto it = std::find_if(state.conversations.begin(), state.conversations.end(),
        [&](const Conversation& c) { return c.id == state.conversationId; });
    Conversation snapshot{state.conversationId, state.conversationTitle,
        state.conversationCreated, updated, state.messages};
    if (it == state.conversations.end()) state.conversations.insert(state.conversations.begin(), snapshot);
    else {
        *it = snapshot;
        std::rotate(state.conversations.begin(), it, it + 1);
    }
    saveConversations(state.conversations);
}

static void beginConversation(AppState& state) {
    storeCurrentConversation(state);
    state.messages.clear();
    state.conversationId = newId();
    state.conversationTitle = "Nouvelle conversation";
    state.conversationCreated = nowText();
    state.scrollOffset = 0;
}

static void loadConversation(AppState& state, int index) {
    if (index < 0 || index >= (int)state.conversations.size()) return;
    const Conversation c = state.conversations[index];
    storeCurrentConversation(state);
    state.conversationId = c.id; state.conversationTitle = c.title;
    state.conversationCreated = c.created; state.messages = c.messages;
    state.scrollOffset = 1000000;
}

static std::string cleanAssistantText(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = (unsigned char)text[i];
        if (i + 1 < text.size() && ((text[i] == '*' && text[i+1] == '*') ||
            (text[i] == '_' && text[i+1] == '_'))) { i += 2; continue; }
        if (text[i] == '`') { ++i; continue; }
        if ((i == 0 || text[i-1] == '\n') && text[i] == '#') {
            while (i < text.size() && (text[i] == '#' || text[i] == ' ')) ++i;
            continue;
        }
        int bytes = c < 0x80 ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
        if (bytes == 4) { i += std::min((size_t)4, text.size() - i); continue; }
        out.append(text, i, std::min((size_t)bytes, text.size() - i));
        i += bytes;
    }
    return out;
}

static bool saveConfig(const Config& cfg) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    std::string json = "{\n  \"puter_token\": \"" + cfg.token
        + "\",\n  \"model\": \"" + cfg.model
        + "\",\n  \"language\": \"" + cfg.language + "\"\n}\n";
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    fclose(f);
    return ok;
}

static std::string jsonEscape(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 16);
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) out += (char)c;
                break;
        }
    }
    return out;
}

static void appendUtf8(std::string& out, unsigned int cp) {
    if (cp <= 0x7F) out += (char)cp;
    else if (cp <= 0x7FF) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

static bool parseJsonStringAt(const std::string& json, size_t quote, std::string& out) {
    if (quote >= json.size() || json[quote] != '"') return false;
    out.clear();
    for (size_t i = quote + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"') return true;
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= json.size()) return false;
        c = json[i];
        switch (c) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (i + 4 >= json.size()) return false;
                unsigned int cp = 0;
                for (int j = 0; j < 4; ++j) {
                    char h = json[++i];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                    else return false;
                }
                appendUtf8(out, cp);
                break;
            }
            default: return false;
        }
    }
    return false;
}

static std::string extractAssistantText(const std::string& json) {
    size_t choices = json.find("\"choices\"");
    if (choices == std::string::npos) return {};
    size_t message = json.find("\"message\"", choices);
    if (message == std::string::npos) return {};
    size_t content = json.find("\"content\"", message);
    if (content == std::string::npos) return {};
    size_t colon = json.find(':', content + 9);
    if (colon == std::string::npos) return {};
    size_t quote = json.find('"', colon + 1);
    std::string out;
    if (!parseJsonStringAt(json, quote, out)) return {};
    return out;
}

static std::string extractApiError(const std::string& json) {
    size_t error = json.find("\"error\"");
    size_t message = json.find("\"message\"", error == std::string::npos ? 0 : error);
    if (message == std::string::npos) return {};
    size_t colon = json.find(':', message + 9);
    size_t quote = json.find('"', colon + 1);
    std::string out;
    parseJsonStringAt(json, quote, out);
    return out;
}

static std::string base64Encode(const std::string& data) {
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        unsigned value = (unsigned char)data[i] << 16;
        if (i + 1 < data.size()) value |= (unsigned char)data[i + 1] << 8;
        if (i + 2 < data.size()) value |= (unsigned char)data[i + 2];
        out += chars[(value >> 18) & 63]; out += chars[(value >> 12) & 63];
        out += i + 1 < data.size() ? chars[(value >> 6) & 63] : '=';
        out += i + 2 < data.size() ? chars[value & 63] : '=';
    }
    return out;
}

static bool imageExtension(const std::string& path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png";
}

static void findLatestImageRec(const std::string& directory, int depth,
                               std::string& bestPath, time_t& bestTime) {
    if (depth > 6) return;
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;
    dirent* entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        std::string path = directory + "/" + entry->d_name;
        struct stat st{};
        if (stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) findLatestImageRec(path, depth + 1, bestPath, bestTime);
        else if (imageExtension(path) && st.st_mtime >= bestTime) { bestTime = st.st_mtime; bestPath = path; }
    }
    closedir(dir);
}

static unsigned long long albumDateKey(const CapsAlbumFileDateTime& d) {
    return (((((((unsigned long long)d.year * 13 + d.month) * 32 + d.day) * 24 + d.hour)
        * 60 + d.minute) * 60 + d.second) * 256 + d.id);
}

static std::string loadLatestImageFromAlbumService() {
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) { printf("[ALBUM] capsaInitialize: 0x%08x\n", rc); return {}; }
    CapsAlbumEntry best{};
    bool found = false;
    unsigned long long bestKey = 0;
    for (CapsAlbumStorage storage : {CapsAlbumStorage_Sd, CapsAlbumStorage_Nand}) {
        u64 count = 0;
        rc = capsaGetAlbumFileCount(storage, &count);
        printf("[ALBUM] stockage=%d count=%llu rc=0x%08x\n", (int)storage,
               (unsigned long long)count, rc);
        if (R_FAILED(rc) || count == 0 || count > 20000) continue;
        std::vector<CapsAlbumEntry> entries((size_t)count);
        u64 written = 0;
        rc = capsaGetAlbumFileList(storage, &written, entries.data(), count);
        if (R_FAILED(rc)) continue;
        for (u64 i = 0; i < written; ++i) {
            u8 type = entries[i].file_id.content;
            if (type != CapsAlbumFileContents_ScreenShot && type != CapsAlbumFileContents_ExtraScreenShot) continue;
            unsigned long long key = albumDateKey(entries[i].file_id.datetime);
            if (!found || key > bestKey) { best = entries[i]; bestKey = key; found = true; }
        }
    }
    std::string result;
    if (found && best.size > 0 && best.size <= 16 * 1024 * 1024) {
        std::vector<unsigned char> bytes((size_t)best.size);
        u64 actual = 0;
        rc = capsaLoadAlbumFile(&best.file_id, &actual, bytes.data(), bytes.size());
        if (R_SUCCEEDED(rc) && actual > 0) {
            result = std::string(CONFIG_DIR) + "/latest_capture.jpg";
            FILE* f = fopen(result.c_str(), "wb");
            if (!f || fwrite(bytes.data(), 1, (size_t)actual, f) != actual) result.clear();
            if (f) fclose(f);
        } else printf("[ALBUM] chargement: 0x%08x\n", rc);
    }
    capsaExit();
    return result;
}

static std::string findLatestAlbumImage() {
    std::string serviceImage = loadLatestImageFromAlbumService();
    if (!serviceImage.empty()) return serviceImage;
    std::string path;
    time_t latest = 0;
    findLatestImageRec("sdmc:/Nintendo/Album", 0, path, latest);
    printf("[ALBUM] fallback SD: %s\n", path.empty() ? "aucune image" : path.c_str());
    return path;
}

static std::string buildRequest(const Config& cfg, const std::vector<Message>& history,
                                const std::string& imagePath) {
    std::string body = "{\"model\":\"" + jsonEscape(cfg.model) + "\",\"messages\":[";
    body += "{\"role\":\"system\",\"content\":\"Tu es ChatbotNX, un assistant utile et amical sur Nintendo Switch. Réponds exclusivement dans la langue demandée, de façon concise. Code de langue: " + jsonEscape(cfg.language) + "\"}";
    size_t start = history.size() > 16 ? history.size() - 16 : 0;
    for (size_t i = start; i < history.size(); ++i) {
        body += ",{\"role\":\"" + jsonEscape(history[i].role) + "\",\"content\":";
        if (!imagePath.empty() && i + 1 == history.size() && history[i].role == "user") {
            std::string bytes = readFile(imagePath.c_str());
            std::string mime = imagePath.size() >= 4 && imagePath.substr(imagePath.size() - 4) == ".png"
                ? "image/png" : "image/jpeg";
            std::string encoded = base64Encode(bytes);
            body += "[{\"type\":\"text\",\"text\":\"" + jsonEscape(history[i].text) + "\"},";
            if (cfg.model.find("claude") != std::string::npos) {
                body += "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\""
                    + mime + "\",\"data\":\"" + encoded + "\"}}]";
            } else {
                body += "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" + mime
                    + ";base64," + encoded + "\"}}]";
            }
        } else body += "\"" + jsonEscape(history[i].text) + "\"";
        body += "}";
    }
    body += "],\"temperature\":0.4,\"max_tokens\":700}";
    return body;
}

static size_t curlWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    static_cast<std::string*>(userdata)->append(ptr, bytes);
    return bytes;
}

static double jsonNumberAfter(const std::string& json, const char* key, size_t start = 0) {
    size_t pos = json.find(std::string("\"") + key + "\"", start);
    if (pos == std::string::npos || (pos = json.find(':', pos)) == std::string::npos) return 0;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

static bool fetchPuterUsage(AppState& state) {
    CURL* curl = curl_easy_init();
    if (!curl) { state.quotaError = "Client HTTPS indisponible."; return false; }
    std::string response;
    std::string auth = "Authorization: Bearer " + state.config.token;
    curl_slist* headers = curl_slist_append(nullptr, auth.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, USAGE_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    CURLcode cc = curl_easy_perform(curl);
    long status = 0; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers); curl_easy_cleanup(curl);
    if (cc != CURLE_OK || status != 200) {
        state.quotaError = cc != CURLE_OK ? curl_easy_strerror(cc) : "HTTP " + std::to_string(status);
        state.quotaLoaded = false; return false;
    }
    size_t info = response.find("\"allowanceInfo\"");
    state.quotaAllowance = jsonNumberAfter(response, "monthUsageAllowance", info);
    state.quotaRemaining = jsonNumberAfter(response, "remaining", info);
    state.quotaLoaded = state.quotaAllowance > 0;
    state.quotaError = state.quotaLoaded ? "" : "Réponse Puter illisible.";
    return state.quotaLoaded;
}

static bool callPuter(const Config& cfg, const std::vector<Message>& history,
                      const std::string& imagePath, std::string& answer, std::string& error) {
    printf("[API] Initialisation HTTPS...\n");
    fflush(stdout);
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Impossible d'initialiser le client HTTPS.";
        return false;
    }
    std::string response;
    std::string body = buildRequest(cfg, history, imagePath);
    printf("[API] Requete prete (%zu octets, %zu messages)\n", body.size(), history.size());
    fflush(stdout);
    std::string auth = "Authorization: Bearer " + cfg.token;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, auth.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");

    curl_easy_setopt(curl, CURLOPT_URL, API_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 90L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatbotNX/2.0");

    printf("[API] Connexion a Puter...\n");
    fflush(stdout);
    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    printf("[API] Termine: curl=%d, HTTP=%ld, reponse=%zu octets\n",
           (int)cc, status, response.size());
    fflush(stdout);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (cc != CURLE_OK) {
        error = std::string("Erreur reseau: ") + curl_easy_strerror(cc);
        return false;
    }
    if (status < 200 || status >= 300) {
        error = extractApiError(response);
        if (error.empty()) error = "Erreur Puter HTTP " + std::to_string(status);
        return false;
    }
    answer = extractAssistantText(response);
    if (answer.empty()) {
        error = "Réponse Puter illisible.";
        printf("[API] Reponse inattendue (%zu octets)\n", response.size());
        return false;
    }
    answer = cleanAssistantText(answer);
    return true;
}

struct RequestJob {
    AppState* state;
    Config config;
    std::vector<Message> history;
    std::string imagePath;
};

static int SDLCALL requestThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    printf("[API] Thread demarre avec une pile dediee.\n");
    fflush(stdout);

    std::string answer, error;
    bool ok = callPuter(job->config, job->history, job->imagePath, answer, error);
    {
        std::lock_guard<std::mutex> lock(job->state->resultMutex);
        job->state->resultText = ok ? answer : error;
        job->state->resultError = !ok;
        job->state->resultReady = true;
    }
    job->state->busy.store(false);
    delete job;
    return 0;
}

static void startRequest(AppState& state, const std::string& imagePath = {}) {
    if (state.busy.exchange(true)) return;
    state.status = "Puter réfléchit...";
    RequestJob* job = new RequestJob{&state, state.config, state.messages, imagePath};
    printf("[API] Creation du thread reseau...\n");
    fflush(stdout);
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(
        requestThread, "puter-http", 2 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.busy.store(false);
        std::lock_guard<std::mutex> lock(state.resultMutex);
        state.resultText = std::string("Impossible de lancer la requête : ") + SDL_GetError();
        state.resultError = true;
        state.resultReady = true;
        return;
    }
    SDL_DetachThread(thread);
}

static bool openKeyboard(std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Message pour ChatbotNX");
    swkbdConfigSetGuideText(&keyboard, "Ecrivez votre message puis validez.");
    swkbdConfigSetOkButtonText(&keyboard, "Envoyer");
    swkbdConfigSetStringLenMax(&keyboard, 1800);
    std::vector<char> buffer(2048, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

static bool openTokenKeyboard(std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetPassword(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Jeton Puter");
    swkbdConfigSetGuideText(&keyboard, "Saisissez le jeton créé depuis le tableau de bord Puter.");
    swkbdConfigSetOkButtonText(&keyboard, "Enregistrer");
    swkbdConfigSetStringLenMax(&keyboard, 1024);
    std::vector<char> buffer(1100, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

static SDL_Color color(Uint8 r, Uint8 g, Uint8 b, Uint8 a = 255) {
    return SDL_Color{r, g, b, a};
}

static void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(renderer, &rect);
}

static void drawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                     int x, int y, SDL_Color c) {
    if (text.empty()) return;
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, text.c_str(), c);
    if (!surface) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (texture) {
        SDL_Rect dst{x, y, surface->w, surface->h};
        SDL_RenderCopy(renderer, texture, nullptr, &dst);
        SDL_DestroyTexture(texture);
    }
    SDL_FreeSurface(surface);
}

static std::vector<std::string> wrapText(TTF_Font* font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    size_t paragraphStart = 0;
    while (paragraphStart <= text.size()) {
        size_t paragraphEnd = text.find('\n', paragraphStart);
        std::string paragraph = text.substr(paragraphStart,
            paragraphEnd == std::string::npos ? std::string::npos : paragraphEnd - paragraphStart);
        std::string line;
        size_t pos = 0;
        while (pos < paragraph.size()) {
            while (pos < paragraph.size() && paragraph[pos] == ' ') ++pos;
            size_t end = paragraph.find(' ', pos);
            std::string word = paragraph.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            std::string candidate = line.empty() ? word : line + " " + word;
            int width = 0;
            TTF_SizeUTF8(font, candidate.c_str(), &width, nullptr);
            if (!line.empty() && width > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        if (!line.empty()) lines.push_back(line);
        else if (paragraph.empty()) lines.push_back("");
        if (paragraphEnd == std::string::npos) break;
        paragraphStart = paragraphEnd + 1;
    }
    return lines;
}

static int messageHeight(TTF_Font* font, const Message& message, int width) {
    return 42 + (int)wrapText(font, message.text, width - 36).size() * 27;
}

static bool languageNeedsUnicodeFont(const std::string& code) {
    return code == "ar" || code == "he" || code == "hi" || code == "vi" || code == "th" ||
           code == "zh-CN" || code == "zh-TW" || code == "ko";
}

static void renderApp(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* small,
                      TTF_Font* unicodeFont, TTF_Font* unicodeSmall,
                      SDL_Texture* qrTexture, AppState& state) {
    const int width = 1280;
    TTF_Font* bodyFont = languageNeedsUnicodeFont(state.config.language) && unicodeFont ? unicodeFont : font;
    TTF_Font* bodySmall = languageNeedsUnicodeFont(state.config.language) && unicodeSmall ? unicodeSmall : small;
    SDL_SetRenderDrawColor(renderer, 9, 9, 15, 255);
    SDL_RenderClear(renderer);

    fillRect(renderer, 0, 0, width, 66, color(25, 24, 58));
    fillRect(renderer, 0, 65, width, 2, color(79, 70, 229));
    fillRect(renderer, 22, 13, 42, 42, color(109, 40, 217));
    drawText(renderer, font, "NX", 27, 19, color(255, 255, 255));
    drawText(renderer, font, "ChatbotNX", 82, 18, color(218, 211, 255));
    drawText(renderer, small, state.conversationTitle, 270, 24, color(167, 139, 250));
    drawText(renderer, small, uiText(state.config, state.busy.load() ? "thinking" : "ready"), 1110, 23,
             state.busy.load() ? color(251, 191, 36) : color(74, 222, 128));

    SDL_Rect clip{0, 67, width, 565};
    SDL_RenderSetClipRect(renderer, &clip);
    int contentWidth = 850;
    int totalHeight = 26;
    for (const Message& m : state.messages) totalHeight += messageHeight(bodyFont, m, contentWidth);
    int maxScroll = std::max(0, totalHeight - clip.h + 20);
    state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));
    int y = 86 - state.scrollOffset;

    if (state.messages.empty()) {
        drawText(renderer, font, uiText(state.config, "welcome"), 430, 270, color(228, 228, 231));
        drawText(renderer, small, uiText(state.config, "start"), 405, 312, color(113, 113, 122));
    } else {
        for (const Message& m : state.messages) {
            bool user = m.role == "user";
            bool error = m.role == "error";
            std::vector<std::string> lines = wrapText(bodyFont, m.text, contentWidth - 36);
            int bubbleH = 30 + (int)lines.size() * 27;
            int x = user ? width - contentWidth - 48 : 48;
            int bubbleW = contentWidth;
            SDL_Color bg = user ? color(79, 70, 229) : (error ? color(69, 10, 10) : color(28, 28, 35));
            fillRect(renderer, x, y, bubbleW, bubbleH, bg);
            std::string label = user ? "VOUS" : (error ? "ERREUR" : "CHATBOTNX");
            if (!m.timestamp.empty()) label += "  " + m.timestamp;
            drawText(renderer, bodySmall, label,
                     x + 18, y + 8, user ? color(199, 210, 254) : color(167, 139, 250));
            int textY = y + 32;
            for (const std::string& line : lines) {
                drawText(renderer, bodyFont, line, x + 18, textY, color(238, 238, 242));
                textY += 27;
            }
            y += bubbleH + 12;
        }
    }
    SDL_RenderSetClipRect(renderer, nullptr);

    fillRect(renderer, 0, 632, width, 88, color(15, 15, 30));
    fillRect(renderer, 0, 632, width, 1, color(49, 46, 129));
    drawText(renderer, small, state.status, 26, 646, color(161, 161, 170));
    drawText(renderer, font, uiText(state.config, "write"), 26, 678, color(228, 228, 231));
    drawText(renderer, font, uiText(state.config, "new"), 190, 678, color(228, 228, 231));
    drawText(renderer, font, uiText(state.config, "conversations"), 390, 678, color(228, 228, 231));
    drawText(renderer, font, uiText(state.config, "scroll"), 700, 678, color(228, 228, 231));
    drawText(renderer, font, std::string("+  ") + uiText(state.config, "options"), 1050, 678, color(228, 228, 231));

    if (state.config.token.empty()) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, 720, color(0, 0, 0, 180));
        fillRect(renderer, 150, 92, 980, 536, color(20, 20, 36));
        fillRect(renderer, 150, 92, 980, 5, color(109, 40, 217));
        drawText(renderer, font, "Configuration Puter requise", 190, 122, color(237, 233, 254));
        if (qrTexture) {
            SDL_Rect qrDst{190, 180, 288, 288};
            SDL_RenderCopy(renderer, qrTexture, nullptr, &qrDst);
        }
        drawText(renderer, small, "Scannez ce QR code avec votre téléphone", 190, 482, color(161, 161, 170));
        drawText(renderer, small, "puter.com/dashboard#account", 190, 510, color(167, 139, 250));
        drawText(renderer, font, "1. Ouvrez le tableau de bord Puter", 535, 190, color(228, 228, 231));
        drawText(renderer, font, "2. Créez un API Token", 535, 235, color(228, 228, 231));
        drawText(renderer, font, "3. Enregistrez-le dans config.json", 535, 280, color(228, 228, 231));
        drawText(renderer, small, "/config/chatbotNX/config.json", 565, 318, color(167, 139, 250));
        drawText(renderer, font, "A  Recharger la configuration", 535, 405, color(74, 222, 128));
        drawText(renderer, font, "Y  Saisir le jeton manuellement", 535, 450, color(251, 191, 36));
        drawText(renderer, font, "+  Quitter", 535, 495, color(228, 228, 231));
        drawText(renderer, small, "Le jeton est masqué et ne sera jamais affiché dans les logs.", 535, 555, color(113, 113, 122));
    }

    auto modal = [&](const std::string& title) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, 720, color(0, 0, 0, 185));
        fillRect(renderer, 220, 90, 840, 540, color(20, 20, 36));
        fillRect(renderer, 220, 90, 840, 5, color(109, 40, 217));
        drawText(renderer, font, title, 260, 122, color(237, 233, 254));
        drawText(renderer, small, uiText(state.config, "back"), 940, 125, color(161, 161, 170));
    };
    auto row = [&](const std::string& text, int index, int yPos) {
        if (state.menuSelection == index) fillRect(renderer, 250, yPos - 7, 780, 42, color(67, 56, 202));
        drawText(renderer, font, text, 275, yPos, color(238, 238, 242));
    };

    if (!state.config.token.empty() && state.screen == Screen::Options) {
        modal(uiText(state.config, "options"));
        std::string languageName = state.config.language;
        for (const auto& language : LANGUAGES) if (state.config.language == language.code) languageName = language.name;
        row(std::string(uiText(state.config, "model")) + "     " + state.config.model, 0, 180);
        row(std::string(uiText(state.config, "language")) + "        " + languageName, 1, 235);
        row(uiText(state.config, "usage"), 2, 290);
        row(uiText(state.config, "token"), 3, 345);
        row(uiText(state.config, "analyze"), 4, 400);
        row(uiText(state.config, "quit"), 5, 455);
        drawText(renderer, small, uiText(state.config, "choose"), 260, 590, color(161, 161, 170));
    } else if (state.screen == Screen::Models) {
        modal(uiText(state.config, "choose_model"));
        for (int i = 0; i < MODEL_COUNT; ++i) row(MODELS[i], i, 170 + i * 48);
        drawText(renderer, small, uiText(state.config, "model_note"), 260, 540, color(161, 161, 170));
        drawText(renderer, small, uiText(state.config, "choose"), 260, 585, color(161, 161, 170));
    } else if (state.screen == Screen::Languages) {
        modal(uiText(state.config, "response_language"));
        int first = std::max(0, state.languageSelection - 7);
        for (int i = first; i < LANGUAGE_COUNT && i < first + 8; ++i) {
            state.menuSelection = state.languageSelection;
            int yPos = 170 + (i - first) * 48;
            if (state.menuSelection == i) fillRect(renderer, 250, yPos - 7, 780, 42, color(67,56,202));
            drawText(renderer, unicodeFont ? unicodeFont : font, LANGUAGES[i].name, 275, yPos, color(238,238,242));
        }
        drawText(renderer, small, std::string(uiText(state.config, "languages_available")) + "     " + uiText(state.config, "choose"), 260, 585, color(161,161,170));
    } else if (state.screen == Screen::Usage) {
        modal(uiText(state.config, "usage_title"));
        if (state.quotaLoaded) {
            double used = state.quotaAllowance - state.quotaRemaining;
            double percent = state.quotaAllowance > 0 ? used * 100.0 / state.quotaAllowance : 0;
            char line[128];
            snprintf(line, sizeof(line), "Quota utilisé : %.1f %%", percent);
            drawText(renderer, font, line, 270, 195, color(228,228,231));
            snprintf(line, sizeof(line), "Restant : %.2f / %.2f USD", state.quotaRemaining / 100000000.0,
                     state.quotaAllowance / 100000000.0);
            drawText(renderer, font, line, 270, 245, color(74,222,128));
            fillRect(renderer, 270, 300, 700, 20, color(39,39,50));
            fillRect(renderer, 270, 300, (int)(700 * std::min(1.0, used / state.quotaAllowance)), 20, color(109,40,217));
        } else drawText(renderer, font, "Erreur Puter : " + state.quotaError, 270, 210, color(248,113,113));
        drawText(renderer, small, "Données mensuelles fournies par Puter en temps réel.", 270, 365, color(161,161,170));
        drawText(renderer, small, uiText(state.config, "refresh"), 270, 410, color(167,139,250));
        drawText(renderer, small, uiText(state.config, "back"), 270, 575, color(161,161,170));
    } else if (state.screen == Screen::Conversations) {
        modal(uiText(state.config, "saved_conversations"));
        if (state.conversations.empty()) drawText(renderer, font, uiText(state.config, "none_saved"), 270, 205, color(161,161,170));
        int first = std::max(0, state.conversationSelection - 7);
        for (int i = first; i < (int)state.conversations.size() && i < first + 8; ++i) {
            state.menuSelection = state.conversationSelection;
            const Conversation& c = state.conversations[i];
            row(c.title + "   " + c.updated, i, 170 + (i - first) * 48);
        }
        drawText(renderer, small, "A Ouvrir    + Gérer    X Nouveau    B Retour", 260, 585, color(161,161,170));
    } else if (state.screen == Screen::ConversationActions) {
        modal(uiText(state.config, "manage_conversation"));
        if (state.conversationSelection < (int)state.conversations.size())
            drawText(renderer, small, state.conversations[state.conversationSelection].title, 270, 170, color(167,139,250));
        row(uiText(state.config, "rename"), 0, 235);
        row(uiText(state.config, "delete"), 1, 290);
        drawText(renderer, small, "A Valider     B Retour", 260, 585, color(161,161,170));
    }

    SDL_RenderPresent(renderer);
}

int main(int argc, char** argv) {
    socketInitializeDefault();
    nxlinkStdio();
    fsdevMountSdmc();
    curl_global_init(CURL_GLOBAL_DEFAULT);
    Result romfsRc = romfsInit();

    bool configCreated = false;
    AppState state;
    state.config = loadConfig(configCreated);
    state.conversations = loadConversations();
    state.conversationId = newId();
    state.conversationCreated = nowText();
    for (const Conversation& c : state.conversations) {
        for (const Message& m : c.messages) {
            state.estimatedTokens += (unsigned long)(m.text.size() / 4 + 1);
            if (m.role == "assistant") ++state.requestCount;
        }
    }
    if (state.config.token.empty()) {
        state.status = "Jeton manquant: editez /config/chatbotNX/config.json sur la carte SD.";
    } else {
        state.status = "A : écrire  |  Modèle : " + state.config.model;
    }
    printf("[CFG] %s, modele=%s, token=%s\n", CONFIG_PATH, state.config.model.c_str(),
           state.config.token.empty() ? "absent" : "present");

    Result plRc = plInitialize(PlServiceType_User);
    if (R_FAILED(plRc)) {
        printf("[FONT] plInitialize: 0x%08x\n", plRc);
        return 1;
    }
    PlFontData fontData{};
    Result fontRc = plGetSharedFontByType(&fontData, PlSharedFontType_Standard);
    if (R_FAILED(fontRc)) {
        printf("[FONT] plGetSharedFontByType: 0x%08x\n", fontRc);
        plExit();
        return 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0 || TTF_Init() != 0) {
        printf("[SDL] Init: %s / %s\n", SDL_GetError(), TTF_GetError());
        plExit();
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("ChatbotNX", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_FULLSCREEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_RWops* rwFont = SDL_RWFromConstMem(fontData.address, (int)fontData.size);
    SDL_RWops* rwSmall = SDL_RWFromConstMem(fontData.address, (int)fontData.size);
    TTF_Font* font = TTF_OpenFontRW(rwFont, 1, 22);
    TTF_Font* small = TTF_OpenFontRW(rwSmall, 1, 17);
    TTF_Font* unicodeFont = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 22) : nullptr;
    TTF_Font* unicodeSmall = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 17) : nullptr;
    SDL_Texture* qrTexture = nullptr;
    if (R_SUCCEEDED(romfsRc)) {
        SDL_Surface* qrSurface = SDL_LoadBMP("romfs:/puter_dashboard_qr.bmp");
        if (qrSurface) {
            qrTexture = SDL_CreateTextureFromSurface(renderer, qrSurface);
            SDL_FreeSurface(qrSurface);
        } else {
            printf("[QR] SDL_LoadBMP: %s\n", SDL_GetError());
        }
    }
    if (!window || !renderer || !font || !small) {
        printf("[SDL] Creation UI: %s / %s\n", SDL_GetError(), TTF_GetError());
        return 1;
    }

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    bool running = true;
    while (running && appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_FINGERDOWN) {
                int tx = (int)(event.tfinger.x * 1280.0f);
                int ty = (int)(event.tfinger.y * 720.0f);
                state.touchActive = true; state.lastTouchY = event.tfinger.y;
                if (state.config.token.empty()) {
                    if (tx > 500 && ty >= 380 && ty < 445) down |= HidNpadButton_A;
                    else if (tx > 500 && ty >= 445 && ty < 500) down |= HidNpadButton_Y;
                    else if (tx > 500 && ty >= 500 && ty < 550) down |= HidNpadButton_Plus;
                } else if (state.screen != Screen::Chat && tx > 900 && ty < 165) down |= HidNpadButton_B;
                else if (state.screen == Screen::Chat && ty >= 632) {
                    if (tx < 175) down |= HidNpadButton_A;
                    else if (tx < 380) down |= HidNpadButton_X;
                    else if (tx < 680) down |= HidNpadButton_Minus;
                    else if (tx > 990) down |= HidNpadButton_Plus;
                } else if (state.screen == Screen::Chat && ty > 70 && ty < 620 && state.messages.empty()) {
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Options && ty >= 155 && ty <= 500) {
                    state.menuSelection = std::min(5, std::max(0, (ty - 155) / 55)); down |= HidNpadButton_A;
                } else if (state.screen == Screen::Models && ty >= 150 && ty <= 525) {
                    state.modelSelection = std::min(MODEL_COUNT - 1, std::max(0, (ty - 150) / 48));
                    state.menuSelection = state.modelSelection; down |= HidNpadButton_A;
                } else if (state.screen == Screen::Languages && ty >= 150 && ty <= 535) {
                    int first = std::max(0, state.languageSelection - 7);
                    state.languageSelection = std::min(LANGUAGE_COUNT - 1,
                        first + std::max(0, (ty - 150) / 48));
                    state.menuSelection = state.languageSelection; down |= HidNpadButton_A;
                } else if (state.screen == Screen::Usage && ty >= 380 && ty <= 455) down |= HidNpadButton_A;
                else if (state.screen == Screen::Conversations && ty >= 560) {
                    if (tx < 430) down |= HidNpadButton_B;
                    else if (tx < 760) down |= HidNpadButton_X;
                    else down |= HidNpadButton_Plus;
                } else if (state.screen == Screen::Conversations && ty >= 150 && ty <= 555) {
                    int first = std::max(0, state.conversationSelection - 7);
                    state.conversationSelection = std::min((int)state.conversations.size() - 1,
                        first + std::max(0, (ty - 150) / 48));
                    if (state.conversationSelection >= 0) down |= HidNpadButton_A;
                } else if (state.screen == Screen::ConversationActions && ty >= 210 && ty <= 335) {
                    state.menuSelection = ty < 275 ? 0 : 1; down |= HidNpadButton_A;
                }
            } else if (event.type == SDL_FINGERMOTION && state.touchActive && state.screen == Screen::Chat) {
                float delta = event.tfinger.y - state.lastTouchY;
                state.scrollOffset -= (int)(delta * 900.0f);
                state.lastTouchY = event.tfinger.y;
            } else if (event.type == SDL_FINGERUP) state.touchActive = false;
        }
        const u64 upMask = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
        const u64 downMask = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
        if (!(held & (upMask | downMask))) state.repeatDirection = 0;
        bool navUp = repeatNavigation(state, down, held, upMask, -1);
        bool navDown = repeatNavigation(state, down, held, downMask, 1);
        if (state.config.token.empty()) {
            if (down & HidNpadButton_Plus) running = false;
            if ((down & HidNpadButton_A) && !state.busy.load()) {
                bool created = false;
                state.config = loadConfig(created);
                state.status = state.config.token.empty()
                    ? "Ajoutez d'abord votre jeton Puter dans config.json."
                    : "Configuration rechargée.";
            }
            if ((down & HidNpadButton_Y) && !state.busy.load()) {
                std::string token;
                if (openTokenKeyboard(token)) {
                    state.config.token = token;
                    if (saveConfig(state.config)) state.status = "Jeton Puter enregistré. A : commencer";
                    else { state.config.token.clear(); state.status = "Impossible d'enregistrer config.json."; }
                }
            }
        } else if (state.screen == Screen::Chat) {
            if (down & HidNpadButton_Plus) { state.screen = Screen::Options; state.menuSelection = 0; }
            if (down & HidNpadButton_Minus) {
                storeCurrentConversation(state);
                state.screen = Screen::Conversations; state.conversationSelection = 0;
                state.menuSelection = 0;
            }
            if ((down & HidNpadButton_X) && !state.busy.load()) {
                beginConversation(state);
                state.status = "Nouvelle conversation.";
            }
            if ((down & HidNpadButton_A) && !state.busy.load()) {
                std::string input;
                if (openKeyboard(input)) {
                    if (state.messages.empty()) {
                        state.conversationTitle = input.substr(0, std::min((size_t)36, input.size()));
                    }
                    state.messages.push_back({"user", input, nowText()});
                    state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                    storeCurrentConversation(state);
                    state.scrollOffset = 1000000;
                    startRequest(state);
                }
            }
            if (held & (HidNpadButton_Up | HidNpadButton_StickLUp)) state.scrollOffset -= 12;
            if (held & (HidNpadButton_Down | HidNpadButton_StickLDown)) state.scrollOffset += 12;
        } else if (state.screen == Screen::Options) {
            if (navUp) state.menuSelection = std::max(0, state.menuSelection - 1);
            if (navDown) state.menuSelection = std::min(5, state.menuSelection + 1);
            if (down & HidNpadButton_B) state.screen = Screen::Chat;
            if (down & HidNpadButton_A) {
                if (state.menuSelection == 0) {
                    state.screen = Screen::Models;
                    state.modelSelection = 0;
                    for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    state.menuSelection = state.modelSelection;
                } else if (state.menuSelection == 1) {
                    state.screen = Screen::Languages;
                    state.languageSelection = 0;
                    for (int i = 0; i < LANGUAGE_COUNT; ++i)
                        if (state.config.language == LANGUAGES[i].code) state.languageSelection = i;
                    state.menuSelection = state.languageSelection;
                } else if (state.menuSelection == 2) {
                    state.status = "Chargement du quota Puter...";
                    fetchPuterUsage(state);
                    state.screen = Screen::Usage;
                }
                else if (state.menuSelection == 3) {
                    std::string token;
                    if (openTokenKeyboard(token)) { state.config.token = token; saveConfig(state.config); }
                } else if (state.menuSelection == 4) {
                    std::string image = findLatestAlbumImage();
                    if (image.empty()) {
                        state.status = "Aucune capture trouvée dans Nintendo/Album.";
                        state.screen = Screen::Chat;
                    } else {
                        std::string question;
                        if (openKeyboard(question)) {
                            if (state.messages.empty()) state.conversationTitle = "Analyse d'une capture";
                            state.messages.push_back({"user", "[Capture] " + question, nowText()});
                            state.estimatedTokens += (unsigned long)(question.size() / 4 + 1);
                            storeCurrentConversation(state);
                            state.screen = Screen::Chat;
                            state.scrollOffset = 1000000;
                            startRequest(state, image);
                        }
                    }
                } else running = false;
            }
        } else if (state.screen == Screen::Models) {
            if (navUp) state.modelSelection = std::max(0, state.modelSelection - 1);
            if (navDown) state.modelSelection = std::min(MODEL_COUNT - 1, state.modelSelection + 1);
            state.menuSelection = state.modelSelection;
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 0; }
            if (down & HidNpadButton_A) {
                state.config.model = MODELS[state.modelSelection]; saveConfig(state.config);
                state.status = "Modèle sélectionné : " + state.config.model;
                state.screen = Screen::Chat;
            }
        } else if (state.screen == Screen::Languages) {
            if (navUp)
                state.languageSelection = std::max(0, state.languageSelection - 1);
            if (navDown)
                state.languageSelection = std::min(LANGUAGE_COUNT - 1, state.languageSelection + 1);
            state.menuSelection = state.languageSelection;
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 1; }
            if (down & HidNpadButton_A) {
                state.config.language = LANGUAGES[state.languageSelection].code;
                saveConfig(state.config);
                state.status = std::string("Langue sélectionnée : ") + LANGUAGES[state.languageSelection].name;
                state.screen = Screen::Chat;
            }
        } else if (state.screen == Screen::Usage) {
            if (down & HidNpadButton_A) fetchPuterUsage(state);
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 2; }
        } else if (state.screen == Screen::Conversations) {
            int last = std::max(0, (int)state.conversations.size() - 1);
            if (navUp) state.conversationSelection = std::max(0, state.conversationSelection - 1);
            if (navDown) state.conversationSelection = std::min(last, state.conversationSelection + 1);
            if (down & HidNpadButton_B) state.screen = Screen::Chat;
            if (down & HidNpadButton_X) { beginConversation(state); state.screen = Screen::Chat; }
            if ((down & HidNpadButton_A) && !state.conversations.empty()) {
                loadConversation(state, state.conversationSelection); state.screen = Screen::Chat;
            }
            if ((down & HidNpadButton_Plus) && !state.conversations.empty()) {
                state.screen = Screen::ConversationActions; state.menuSelection = 0;
            }
        } else if (state.screen == Screen::ConversationActions) {
            if (navUp) state.menuSelection = 0;
            if (navDown) state.menuSelection = 1;
            if (down & HidNpadButton_B) { state.screen = Screen::Conversations; state.menuSelection = state.conversationSelection; }
            if ((down & HidNpadButton_A) && state.conversationSelection < (int)state.conversations.size()) {
                Conversation& selected = state.conversations[state.conversationSelection];
                if (state.menuSelection == 0) {
                    std::string name;
                    if (openKeyboard(name) && !name.empty()) {
                        selected.title = name.substr(0, std::min((size_t)48, name.size()));
                        if (selected.id == state.conversationId) state.conversationTitle = selected.title;
                        saveConversations(state.conversations);
                    }
                    state.screen = Screen::Conversations;
                } else {
                    bool wasCurrent = selected.id == state.conversationId;
                    state.conversations.erase(state.conversations.begin() + state.conversationSelection);
                    saveConversations(state.conversations);
                    if (wasCurrent) {
                        state.messages.clear();
                        state.conversationId = newId();
                        state.conversationTitle = "Nouvelle conversation";
                        state.conversationCreated = nowText();
                    }
                    state.conversationSelection = std::min(state.conversationSelection,
                        std::max(0, (int)state.conversations.size() - 1));
                    state.screen = Screen::Conversations;
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(state.resultMutex);
            if (state.resultReady) {
                state.messages.push_back({state.resultError ? "error" : "assistant", state.resultText, nowText()});
                if (!state.resultError) {
                    ++state.requestCount;
                    state.estimatedTokens += (unsigned long)(state.resultText.size() / 4 + 1);
                }
                state.status = state.resultError ? "La requête a échoué." : "Réponse reçue. A : continuer";
                state.resultReady = false;
                state.scrollOffset = 1000000;
                storeCurrentConversation(state);
            }
        }
        renderApp(renderer, font, small, unicodeFont, unicodeSmall, qrTexture, state);
        SDL_Delay(16);
    }

    while (state.busy.load()) SDL_Delay(20);
    storeCurrentConversation(state);
    if (qrTexture) SDL_DestroyTexture(qrTexture);
    if (unicodeSmall) TTF_CloseFont(unicodeSmall);
    if (unicodeFont) TTF_CloseFont(unicodeFont);
    TTF_CloseFont(small);
    TTF_CloseFont(font);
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
