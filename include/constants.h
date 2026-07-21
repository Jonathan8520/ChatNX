#pragma once

// ============================================================================
//  CONSTANTS — SD paths, Puter endpoints, models and languages.
// ============================================================================

inline constexpr const char* CONFIG_DIR    = "sdmc:/config/ChatNX";
inline constexpr const char* CONFIG_PATH   = "sdmc:/config/ChatNX/config.json";
inline constexpr const char* HISTORY_PATH  = "sdmc:/config/ChatNX/conversations.cnx";

// Pre-rename location — migrated to CONFIG_DIR on first launch (see store.cpp).
inline constexpr const char* LEGACY_CONFIG_DIR = "sdmc:/config/chatbotNX";

// Voice dictation: hard cap on a single recording (seconds). Capture auto-stops
// here — enforced in main.cpp (UI timer) and audio.cpp (buffer cap), and shown
// in the REC indicator (ui.cpp). Kept modest to limit STT quota per clip.
inline constexpr int MIC_MAX_SECONDS = 15;

inline constexpr const char* API_URL   = "https://api.puter.com/puterai/openai/v1/chat/completions";
inline constexpr const char* USAGE_URL = "https://api.puter.com/metering/usage";
inline constexpr const char* IMAGE_URL = "https://api.puter.com/drivers/call";  // txt2img driver

// Curated shortlist — every ID here was verified to return 200 on the Puter
// puterai chat endpoint (2026-07). The endpoint also accepts provider-prefixed
// IDs (e.g. "anthropic/claude-sonnet-5") and any other model via the on-screen
// "custom model" row, so this list is just the manette-friendly default set.
inline constexpr const char* MODELS[] = {
    "gpt-5.4-nano", "gpt-5.5", "claude-haiku-4-5", "claude-sonnet-5",
    "claude-fable-5", "gemini-3.5-flash", "deepseek-v4-flash"
};
inline constexpr int MODEL_COUNT = (int)(sizeof(MODELS) / sizeof(MODELS[0]));

// Rough cost tier per model, index-aligned with MODELS[], derived from live Puter
// metering (output-token $/unit). 0 = cheap (~$0.00/msg), 1 = pricey, 2 = very
// pricey. Rendered as coloured $/$$/$$$ badges on the Models screen so free-tier
// users ($0.25 allowance) can see what burns their quota. Fable is the priciest.
inline constexpr int MODEL_TIER[] = { 0, 1, 0, 1, 2, 0, 0 };

// Image-generation engines (Puter /drivers/call). Cost per image varies a lot:
// FLUX (Cloudflare/Together) ~free, gpt-image ~$0.01, Gemini ~$0.04. Labels are
// hardcoded on purpose (kept out of i18n). `model` is empty for drivers that pick
// their own default; the `together` driver REQUIRES an explicit model (it 400s
// with "Model not found: undefined" otherwise).
//
// NOTE: replicate-image-generation was DROPPED (2026-07-14). Live test showed the
// Puter driver hangs ~77 s then returns HTTP 500 "Internal Server Error" on every
// call — broken server-side, nothing fixable here. Cloudflare/Together are the
// same FLUX-eco path and work. Any driver ID can still be typed via the on-screen
// "custom driver" row. Don't add/re-add a driver without a fresh live 200.
//
// Together returns `result` as a short URL (not a base64 data-URL); generateImage
// (net.cpp) fetches that URL to get the image bytes.
struct ImageEngine { const char* label; const char* driver; const char* model; };
inline constexpr ImageEngine IMAGE_ENGINES[] = {
    {"OpenAI (gpt-image)",    "openai-image-generation",     ""},
    {"Cloudflare FLUX (eco)", "cloudflare-image-generation", ""},
    {"Together FLUX (eco)",   "together-image-generation",   "black-forest-labs/FLUX.1-schnell"},
    {"Gemini (Nano Banana)",  "gemini-image-generation",     ""},
    {"xAI Grok",              "xai-image-generation",        ""},
};
inline constexpr int IMAGE_ENGINE_COUNT = (int)(sizeof(IMAGE_ENGINES) / sizeof(IMAGE_ENGINES[0]));

// Cost tier per image engine (index-aligned with IMAGE_ENGINES), from live Puter
// pricing: 0 = ~$0.00 (eco), 1 = ~$0.01-0.02, 2 = ~$0.04. Rendered as $/$$/$$$.
inline constexpr int IMAGE_TIER[] = { 1, 0, 0, 2, 1 };

struct LanguageChoice { const char* code; const char* name; };

inline constexpr LanguageChoice LANGUAGES[] = {
    {"en", "English"}, {"fr", "Français"}, {"es", "Español"}, {"de", "Deutsch"},
    {"it", "Italiano"}, {"pt", "Português"}, {"nl", "Nederlands"}, {"tr", "Türkçe"},
    {"pl", "Polski"}, {"ru", "Русский"}, {"uk", "Українська"}, {"cs", "Čeština"},
    {"ro", "Română"}, {"el", "Ελληνικά"}, {"ar", "العربية"}, {"he", "עברית"},
    {"hi", "हिन्दी"}, {"id", "Bahasa Indonesia"}, {"vi", "Tiếng Việt"}, {"th", "ไทย"},
    {"zh-CN", "简体中文"}, {"zh-TW", "繁體中文"}, {"ja", "日本語"}, {"ko", "한국어"},
    {"sv", "Svenska"}, {"no", "Norsk"}, {"da", "Dansk"}, {"fi", "Suomi"}
};
inline constexpr int LANGUAGE_COUNT = (int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0]));
