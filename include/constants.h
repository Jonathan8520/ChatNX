#pragma once

// ============================================================================
//  CONSTANTS — SD paths, service endpoints, languages.
// ============================================================================

inline constexpr const char* CONFIG_DIR    = "sdmc:/config/ChatNX";
inline constexpr const char* CONFIG_PATH   = "sdmc:/config/ChatNX/config.json";
inline constexpr const char* HISTORY_PATH  = "sdmc:/config/ChatNX/conversations.cnx";
// The last free-model list fetched from Kilo, so the model picker and the
// vision choice work on the next launch even before (or without) the network.
inline constexpr const char* MODELS_CACHE_PATH = "sdmc:/config/ChatNX/models_cache.json";

// Pre-rename location — migrated to CONFIG_DIR on first launch (see store.cpp).
inline constexpr const char* LEGACY_CONFIG_DIR = "sdmc:/config/chatbotNX";

// Voice dictation: hard cap on a single recording (seconds). Capture auto-stops
// here — enforced in app.cpp (UI timer) and audio.cpp (buffer cap), and shown
// in the REC indicator (ui.cpp). Far below the service's own 60 s per
// anonymous request; long enough for a question, short enough to upload fast.
inline constexpr int MIC_MAX_SECONDS = 15;

// The version shown in the UI, injected by the Makefile from APP_VERSION so the
// NACP metadata and the Options screen can never disagree. The fallback only
// applies to builds driven by something other than this Makefile.
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"
#endif

// ---- AI services: all anonymous, no account, no key -----------------------
//
// Kilo Gateway (chat + screenshot questions), OpenAI-compatible. Anonymous
// callers get the free models only, 200 requests per hour per IP.
inline constexpr const char* KILO_BASE       = "https://api.kilo.ai/api/gateway";
inline constexpr const char* KILO_CHAT_URL   = "https://api.kilo.ai/api/gateway/chat/completions";
inline constexpr const char* KILO_MODELS_URL = "https://api.kilo.ai/api/gateway/models";

// Kilo's free router: it picks a free model per request. Text only: a request
// whose messages carry an image is rejected with HTTP 400.
inline constexpr const char* TEXT_MODEL_AUTO = "kilo-auto/free";

// LAST-RESORT defaults, used only while the free-model catalog (GET /models)
// is unavailable: no network yet at startup and no cached copy. Free model IDs
// come and go, so these WILL rot; the catalog always wins when it is known.
// Free text models kilo-auto/free routed to on 2026-12-06, for the one retry
// after an empty answer:
inline constexpr const char* TEXT_RETRY_FALLBACK[] = {
    "nvidia/nemotron-3-ultra-550b-a55b:free",
    "baidu/ernie-5.5-flash-preview:free",
    "reflection/beam-contributor",
};
// A free model that takes images (read a Japanese dialogue box correctly):
inline constexpr const char* VISION_MODEL_FALLBACK = "nvidia/nemotron-3.5-super-vl:free";

// Pollinations Classic image API: GET <url><escaped prompt>?width=...,
// answers a JPEG directly. No key; one image at a time per connection, at
// least IMAGE_COOLDOWN_SECONDS apart, HTTP 402 + Retry-After beyond that.
inline constexpr const char* POLLINATIONS_IMAGE_URL = "https://image.pollinations.ai/prompt/";
inline constexpr int IMAGE_COOLDOWN_SECONDS = 45;

// OVHcloud AI Endpoints (dictation), OpenAI-compatible transcription, no key:
// 2 requests per minute per connection and model. The documented router host
// answered every anonymous call from a cloud IP with a 429 carrying a YEARLY
// cap (2026-12-06), while the model's own host (the catalog's api_base_url)
// transcribed. So the model host goes first and the router is the fallback,
// used only if the first stops existing (404, or the name no longer resolves).
inline constexpr const char* OVH_STT_URL =
    "https://whisper-large-v3-turbo.endpoints.kepler.ai.cloud.ovh.net/api/openai_compat/v1/audio/transcriptions";
inline constexpr const char* OVH_STT_FALLBACK_URL =
    "https://oai.endpoints.kepler.ai.cloud.ovh.net/v1/audio/transcriptions";
inline constexpr const char* OVH_STT_MODEL = "whisper-large-v3-turbo";

// The config value meaning "let ChatNX pick a free model" (see Config::model).
inline constexpr const char* MODEL_AUTO = "auto";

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
