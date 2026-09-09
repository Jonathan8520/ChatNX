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

// The version shown in the UI, injected by the Makefile from APP_VERSION so the
// NACP metadata and the Options screen can never disagree. The fallback only
// applies to builds driven by something other than this Makefile.
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"
#endif

// Puter's universal driver endpoint. The old OpenAI-compatible chat route
// (/puterai/openai/v1/chat/completions) became subscription-only in Sept 2026:
// it answers 402 "subscription_required" on every free account, which is what
// ChatNX users have. The free path is the same `ai-chat` driver puter.js uses,
// so chat, image generation and speech-to-text now all go through /drivers/call.
inline constexpr const char* API_URL   = "https://api.puter.com/drivers/call";
inline constexpr const char* USAGE_URL = "https://api.puter.com/metering/usage";
inline constexpr const char* IMAGE_URL = "https://api.puter.com/drivers/call";  // txt2img driver

// Chat is a driver call like everything else. `ai-chat` is the ONLY driver on
// the puter-chat-completion interface (every provider name — openai, claude,
// gemini… — answers "Driver not found"); it routes to the provider itself from
// the `model` argument, and normalises both OpenAI- and Anthropic-shaped
// message content, so the per-family payload in buildRequest still applies.
inline constexpr const char* CHAT_INTERFACE = "puter-chat-completion";
inline constexpr const char* CHAT_DRIVER    = "ai-chat";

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

// Image-generation engines (Puter /drivers/call). Labels are hardcoded on purpose
// (kept out of i18n). `model` is empty for drivers that pick their own default.
//
// Measured cost per 1024x1024 image, Sept 2026, by diffing the metering counter
// (the monthly free allowance is 1000 credits — see the Usage screen):
//   openai-image-generation, no model  ->  gpt-image-1-mini "low",  4.4 credits
//   openai-image-generation, gpt-image-1                        -> 22.3 credits
//   xai-image-generation                                        -> 40.0 credits
//   gemini-image-generation                                     -> 77.8 credits
// There is no longer a free image engine: Cloudflare and Together were the two
// ~$0.00 FLUX options and both are broken server-side (see below).
//
// DROPPED, all three broken on Puter's side — do not re-add without a fresh live
// 200, none of this is fixable from here:
//   cloudflare-image-generation — the Puter driver injects width/height/num_steps
//     that Cloudflare's schema now rejects ("Additional or unevaluated properties
//     not allowed"); sending our own values does not override them.
//   together-image-generation — Puter whitelists FLUX.1-schnell / FLUX.1-krea-dev,
//     but Together answers "Unable to access non-serverless model" for each, and
//     every other name fails Puter's whitelist first.
//   replicate-image-generation — hangs ~60 s then errors out (2026-07 and again
//     2026-09, different message each time).
// Any driver ID can still be typed via the on-screen "custom driver" row.
//
// Some drivers return `result` as a plain URL rather than a base64 data-URL (xAI
// does today); generateImage (net.cpp) fetches that URL to get the image bytes.
struct ImageEngine { const char* label; const char* driver; const char* model; };
inline constexpr ImageEngine IMAGE_ENGINES[] = {
    {"OpenAI (gpt-image mini)", "openai-image-generation", ""},
    {"OpenAI (gpt-image HD)",   "openai-image-generation", "gpt-image-1"},
    {"xAI Grok",                "xai-image-generation",    ""},
    {"Gemini (Nano Banana)",    "gemini-image-generation", ""},
};
inline constexpr int IMAGE_ENGINE_COUNT = (int)(sizeof(IMAGE_ENGINES) / sizeof(IMAGE_ENGINES[0]));

// Cost tier per image engine (index-aligned with IMAGE_ENGINES), from the credit
// costs above: 0 = cheapest (~4 cr), 1 = ~20-40 cr, 2 = ~78 cr. Rendered as $/$$/$$$.
inline constexpr int IMAGE_TIER[] = { 0, 1, 1, 2 };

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
