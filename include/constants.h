#pragma once

// ============================================================================
//  CONSTANTS — SD paths, Puter endpoints, models and languages.
// ============================================================================

inline constexpr const char* CONFIG_DIR    = "sdmc:/config/ChatNX";
inline constexpr const char* CONFIG_PATH   = "sdmc:/config/ChatNX/config.json";
inline constexpr const char* HISTORY_PATH  = "sdmc:/config/ChatNX/conversations.cnx";

// Pre-rename location — migrated to CONFIG_DIR on first launch (see store.cpp).
inline constexpr const char* LEGACY_CONFIG_DIR = "sdmc:/config/chatbotNX";

inline constexpr const char* API_URL   = "https://api.puter.com/puterai/openai/v1/chat/completions";
inline constexpr const char* USAGE_URL = "https://api.puter.com/metering/usage";

inline constexpr const char* MODELS[] = {
    "gpt-5.4-nano", "gpt-5-nano", "gpt-5-mini",
    "claude-haiku-4-5", "claude-sonnet-4-6", "gemini-2.5-flash", "deepseek-chat"
};
inline constexpr int MODEL_COUNT = (int)(sizeof(MODELS) / sizeof(MODELS[0]));

struct LanguageChoice { const char* code; const char* name; };

inline constexpr LanguageChoice LANGUAGES[] = {
    {"fr", "Français"}, {"en", "English"}, {"es", "Español"}, {"de", "Deutsch"},
    {"it", "Italiano"}, {"pt", "Português"}, {"nl", "Nederlands"}, {"tr", "Türkçe"},
    {"pl", "Polski"}, {"ru", "Russkiy"}, {"uk", "Ukraïns'ka"}, {"cs", "Čeština"},
    {"ro", "Română"}, {"el", "Elliniká"}, {"ar", "Al-'Arabiyyah"}, {"he", "Ivrit"},
    {"hi", "Hindi"}, {"id", "Bahasa Indonesia"}, {"vi", "Tiếng Việt"}, {"th", "Thai"},
    {"zh-CN", "简体中文"}, {"zh-TW", "繁體中文"}, {"ja", "日本語"}, {"ko", "한국어"},
    {"sv", "Svenska"}, {"no", "Norsk"}, {"da", "Dansk"}, {"fi", "Suomi"}
};
inline constexpr int LANGUAGE_COUNT = (int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0]));
