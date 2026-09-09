#include "net.h"
#include "constants.h"
#include "history.h"
#include "i18n.h"
#include "json.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <curl/curl.h>

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <vector>

// Lowercase ASCII only. Leaves UTF-8 multibyte sequences (accents) untouched, so
// their bytes still match literal keywords used for matching.
static std::string asciiLower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

// Maps a transport/HTTP failure to a stable error CODE. Runs on a network worker
// thread, so it must NOT call uiText() — the global i18n tables are shared with
// (and reloaded by) the render thread, and touching them here raced and crashed
// the Usage screen. The main thread turns the code into text via netErrorText().
static NetError classifyError(long status, CURLcode cc) {
    if (cc != CURLE_OK)
        return (cc == CURLE_OPERATION_TIMEDOUT) ? NetError::Timeout : NetError::Network;
    if (status == 401 || status == 403) return NetError::AuthInvalid;
    if (status == 429)                  return NetError::RateLimited;
    if (status >= 500)                  return NetError::ServerDown;
    return NetError::Rejected;
}

// Localizes a NetError. MAIN THREAD ONLY (see net.h). `apiDetail` is Puter's own
// error text, appended in parentheses when present and short.
std::string netErrorText(const Config& cfg, NetError code, const std::string& apiDetail) {
    const char* key;
    switch (code) {
        case NetError::ClientInit:  key = "net_err_client";   break;
        case NetError::Network:     key = "net_err_network";  break;
        case NetError::Timeout:     key = "net_err_timeout";  break;
        case NetError::AuthInvalid: key = "net_err_auth";     break;
        case NetError::RateLimited: key = "net_err_rate";     break;
        case NetError::ServerDown:  key = "net_err_server";   break;
        case NetError::BadResponse: key = "net_err_response"; break;
        case NetError::Rejected:
        case NetError::None:
        default:                    key = "net_err_rejected"; break;
    }
    std::string msg = uiText(cfg, key);
    if (!apiDetail.empty() && apiDetail.size() < 120) msg += " (" + apiDetail + ")";
    // A model Puter renamed/removed comes back as a "rejected" with a model-related
    // detail. Point the user at the fix (pick another model) instead of a dead end —
    // the curated MODELS[] list will inevitably rot over the app's unmaintained life.
    if (code == NetError::Rejected && asciiLower(apiDetail).find("model") != std::string::npos) {
        msg += " ";
        msg += uiText(cfg, "net_err_model_hint");
    }
    return msg;
}

// Human-readable name for a language code (e.g. "fr" -> "Français"), falling
// back to the raw code. Pure lookup over the constexpr LANGUAGES table, so it is
// safe to call from the network worker thread (no shared mutable state).
static std::string languageName(const std::string& code) {
    for (int i = 0; i < LANGUAGE_COUNT; ++i)
        if (code == LANGUAGES[i].code) return LANGUAGES[i].name;
    return code;
}

// System prompt: honest about what the app is (a homebrew via Puter, not an
// official service) and tailored to the display constraints (plain text, narrow
// screen). The renderer can't display Markdown, so we ask the model to avoid it.
// The language is given by name and ISO code (small models follow a bare code
// less reliably), and we state the app's hard limits so the model doesn't claim
// capabilities it lacks (no browsing, no real-time data, no image generation).
static std::string systemPrompt(const Config& cfg) {
    return std::string(
        "You are the assistant inside ChatNX, an unofficial homebrew app running on a "
        "Nintendo Switch and talking to the Puter AI gateway. You are not a Nintendo product. "
        "Reply only in ") + languageName(cfg.language) + " (ISO code \"" + cfg.language + "\"). "
        "Be concise and practical — the screen is small. "
        "You cannot browse the web or access real-time information; if asked to do so, say so "
        "briefly instead of pretending. Image generation IS available — the app creates the "
        "picture itself when the user asks for one, so never tell the user you cannot make images. "
        "Use plain text only: no Markdown, no code fences, no asterisks, no headings.";
}

static std::string buildRequest(const Config& cfg, const std::vector<Message>& history,
                                bool withTemperature) {
    // Chat goes through the universal driver endpoint: the real request is the
    // `args` object, wrapped in the interface/driver/method envelope.
    std::string body = std::string("{\"interface\":\"") + CHAT_INTERFACE + "\",\"driver\":\""
        + CHAT_DRIVER + "\",\"method\":\"complete\",\"args\":{";
    body += "\"model\":\"" + jsonEscape(cfg.model) + "\",\"messages\":[";
    body += "{\"role\":\"system\",\"content\":\"" + jsonEscape(systemPrompt(cfg)) + "\"}";
    // Windowing, error-bubble removal and same-role merging all live in
    // apiHistory (history.cpp) so they can be tested off-console; this loop only
    // renders what comes back.
    const std::vector<Message> turns = apiHistory(history, 16);
    for (const Message& m : turns) {
        body += ",{\"role\":\"" + jsonEscape(m.role) + "\",\"content\":";
        // Image bytes were pre-read on the main thread into Message::imageData
        // (Horizon fsdev is not thread-safe), so this worker touches no files.
        if (!m.imageData.empty() && m.role == "user") {
            const std::string& mp = m.imagePath;
            std::string mime = mp.size() >= 4 && mp.substr(mp.size() - 4) == ".png"
                ? "image/png" : "image/jpeg";
            std::string encoded = base64Encode(m.imageData);
            body += "[{\"type\":\"text\",\"text\":\"" + jsonEscape(m.text) + "\"},";
            if (cfg.model.find("claude") != std::string::npos) {
                body += "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\""
                    + mime + "\",\"data\":\"" + encoded + "\"}}]";
            } else {
                body += "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" + mime
                    + ";base64," + encoded + "\"}}]";
            }
        } else {
            // Never emit empty content: Puter/Claude reject a message with no content,
            // and a generated-image assistant turn carries only an imagePath (no text).
            std::string content = m.text;
            if (content.empty())
                content = m.imagePath.empty() ? " " : "[generated an image]";
            body += "\"" + jsonEscape(content) + "\"";
        }
        body += "}";
    }
    body += "]";
    if (withTemperature) body += ",\"temperature\":0.4";
    body += ",\"max_tokens\":700}}";
    return body;
}

// Strips any residual Markdown from the response (the renderer shows plain text).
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

// Hard ceiling on any single HTTP response buffered in memory. Far above any
// legitimate payload (a 1024x1024 base64 data-URL is ~2 MB) but bounds a hostile
// or runaway endpoint — notably the foreign image-result host fetched by
// httpGetBinary — so it can't grow the buffer until std::bad_alloc → terminate.
static constexpr size_t MAX_RESPONSE_BYTES = 16 * 1024 * 1024;

static size_t curlWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    auto* s = static_cast<std::string*>(userdata);
    if (s->size() + bytes > MAX_RESPONSE_BYTES) return 0;  // short write aborts (CURLE_WRITE_ERROR)
    s->append(ptr, bytes);
    return bytes;
}

// GET an arbitrary URL into a byte buffer, following redirects. Used for image
// drivers (e.g. Together) whose `result` is a link to the image rather than an
// inline base64 data-URL. No Authorization header: the URL is a provider CDN
// link on a foreign host, so we must NOT leak the Puter token to it.
static bool httpGetBinary(const std::string& url, std::string& out) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");
    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    return cc == CURLE_OK && status >= 200 && status < 300 && out.size() >= 8;
}

// ---- Quota -----------------------------------------------------------------

static bool fetchPuterUsageImpl(const std::string& token,
                                double& allowance, double& remaining,
                                std::vector<UsageEntry>& details,
                                NetError& code, std::string& apiDetail) {
    CURL* curl = curl_easy_init();
    if (!curl) { code = NetError::ClientInit; return false; }
    std::string response;
    std::string auth = "Authorization: Bearer " + token;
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
        code = classifyError(status, cc);
        apiDetail.clear();
        return false;
    }
    size_t info = response.find("\"allowanceInfo\"");
    allowance = jsonNumberAfter(response, "monthUsageAllowance", info);
    remaining = jsonNumberAfter(response, "remaining", info);
    if (allowance <= 0) { code = NetError::BadResponse; return false; }

    // Per-resource breakdown — the same data the Puter dashboard shows under
    // "Usage Details". It's a JSON object of "provider:model:type" -> {cost,count,
    // units}; walk the entries by hand (no full JSON parser here) and sort by cost.
    details.clear();
    size_t up = response.find("\"usage\":{");
    if (up != std::string::npos) {
        size_t i = up + 8;                 // points at the opening '{'
        int depth = 0; size_t blockStart = i, blockEnd = i;
        for (; i < response.size(); ++i) {
            if (response[i] == '{') ++depth;
            else if (response[i] == '}') { if (--depth == 0) { blockEnd = i; break; } }
        }
        const std::string block = response.substr(blockStart, blockEnd - blockStart + 1);
        size_t p = 1;                      // skip the block's own '{'
        while (p < block.size()) {
            size_t k1 = block.find('"', p);       if (k1 == std::string::npos) break;
            size_t k2 = block.find('"', k1 + 1);  if (k2 == std::string::npos) break;
            size_t ob = block.find('{', k2);      if (ob == std::string::npos) break;
            size_t oe = block.find('}', ob);      if (oe == std::string::npos) break;
            const std::string obj = block.substr(ob, oe - ob + 1);
            UsageEntry e;
            e.name  = block.substr(k1 + 1, k2 - k1 - 1);
            e.cost  = jsonNumberAfter(obj, "cost");
            e.count = (long)jsonNumberAfter(obj, "count");
            e.units = (long)jsonNumberAfter(obj, "units");
            details.push_back(std::move(e));
            p = oe + 1;
        }
        std::sort(details.begin(), details.end(),
                  [](const UsageEntry& a, const UsageEntry& b) { return a.cost > b.cost; });
    }
    return true;
}

static int SDLCALL quotaThread(void* userdata) {
    QuotaJob* job = static_cast<QuotaJob*>(userdata);
    double allowance = 0, remaining = 0;
    std::vector<UsageEntry> details;
    NetError code = NetError::None;
    std::string apiDetail;
    bool ok = fetchPuterUsageImpl(job->token, allowance, remaining, details, code, apiDetail);
    {
        std::lock_guard<std::mutex> lock(job->state->quotaMutex);
        if (ok) {
            job->state->quotaAllowance = allowance;
            job->state->quotaRemaining = remaining;
            job->state->usageDetails = std::move(details);
            job->state->quotaLoaded = true;
            job->state->quotaErrorCode = NetError::None;
            job->state->quotaApiDetail.clear();
        } else {
            job->state->quotaLoaded = false;
            job->state->quotaErrorCode = code;
            job->state->quotaApiDetail = apiDetail;
        }
        job->state->quotaResultReady = true;
    }
    job->state->quotaBusy.store(false);
    delete job;
    return 0;
}

void startQuotaFetch(AppState& state) {
    if (state.quotaBusy.exchange(true)) return;
    state.quotaResultReady = false;
    QuotaJob* job = new QuotaJob{&state, state.config.token};
    // curl + mbedTLS need a large stack for the HTTPS handshake, like the chat
    // and STT threads. The default SDL stack overflows here (crashed on Usage).
    SDL_Thread* t = SDL_CreateThreadWithStackSize(quotaThread, "quota-http", 2 * 1024 * 1024, job);
    if (!t) { delete job; state.quotaBusy.store(false); return; }
    SDL_DetachThread(t);
}

// ---- Chat request ----------------------------------------------------------

// One POST to the driver endpoint. Split out of callPuter so the temperature
// fallback below can replay the request without duplicating the curl setup.
static bool postChat(const Config& cfg, const std::string& body,
                     std::string& response, long& status, CURLcode& cc) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    response.clear();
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
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");

    cc = curl_easy_perform(curl);
    status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return true;
}

static bool callPuter(const Config& cfg, const std::vector<Message>& history,
                      std::string& answer, NetError& code, std::string& apiDetail) {
    std::string response;
    long status = 0;
    CURLcode cc = CURLE_OK;
    if (!postChat(cfg, buildRequest(cfg, history, true), response, status, cc)) {
        code = NetError::ClientInit; return false;
    }

    // Some models (OpenAI's reasoning line — gpt-5.5 today) accept only their
    // default temperature and hard-fail on ours. The set isn't knowable ahead of
    // time, least of all for an ID typed into the "custom model" row, so rather
    // than carry a list that rots we let the server tell us and replay once
    // without the parameter. Every model answers fine that way; only the models
    // that reject it lose the deliberate 0.4.
    if (cc == CURLE_OK && status == 400 && response.find("temperature") != std::string::npos)
        postChat(cfg, buildRequest(cfg, history, false), response, status, cc);

    if (cc != CURLE_OK) {
        code = classifyError(0, cc);
        return false;
    }
    if (status < 200 || status >= 300) {
        code = classifyError(status, CURLE_OK);
        apiDetail = extractApiError(response);
        return false;
    }
    // /drivers/call can answer HTTP 200 with the failure inside the body, so a
    // 2xx is not proof of success on its own (same guard as generateImage).
    if (response.find("\"success\":true") == std::string::npos) {
        code = NetError::Rejected;
        apiDetail = extractApiError(response);
        return false;
    }
    answer = extractAssistantText(response);
    if (answer.empty()) { code = NetError::BadResponse; return false; }
    answer = cleanAssistantText(answer);
    return true;
}

// MAIN THREAD ONLY: pre-read every image the request will embed, so the worker
// never touches the filesystem (Horizon fsdev isn't thread-safe). Folds the
// current-turn image (if any) into the last user message, then loads the bytes
// for every user message that carries an image path.
static void preloadRequestImages(std::vector<Message>& history, const std::string& currentImagePath) {
    if (!currentImagePath.empty() && !history.empty()) {
        Message& last = history.back();
        if (last.role == "user" && last.imagePath.empty()) last.imagePath = currentImagePath;
    }
    for (auto& m : history)
        if (m.role == "user" && !m.imagePath.empty() && m.imageData.empty())
            m.imageData = readFile(m.imagePath.c_str());
}

static int SDLCALL requestThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    std::string answer, apiDetail;
    NetError code = NetError::None;
    bool ok = callPuter(job->config, job->history, answer, code, apiDetail);
    {
        std::lock_guard<std::mutex> lock(job->state->resultMutex);
        job->state->resultText      = ok ? answer : std::string();
        job->state->resultError     = !ok;
        job->state->resultErrorCode = code;
        job->state->resultApiDetail = apiDetail;
        job->state->resultReady = true;
    }
    job->state->busy.store(false);
    delete job;
    return 0;
}

void startRequest(AppState& state, const std::string& imagePath) {
    if (state.busy.exchange(true)) return;
    state.status = uiText(state.config, "ai_thinking");
    state.pendingConvId = state.conversationId;   // route the answer back to this chat
    state.typingBorn    = SDL_GetTicks();          // anchor the typing-dots intro
    RequestJob* job = new RequestJob{&state, state.config, state.messages};
    preloadRequestImages(job->history, imagePath);   // main-thread file reads
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(
        requestThread, "puter-http", 2 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.busy.store(false);
        std::lock_guard<std::mutex> lock(state.resultMutex);
        state.resultText.clear();
        state.resultError     = true;
        state.resultErrorCode = NetError::ClientInit;
        state.resultApiDetail = SDL_GetError();
        state.resultReady     = true;
        return;
    }
    SDL_DetachThread(thread);
}

// ---- Image generation (natural-language intent -> Puter drivers) -----------

// Fallback used ONLY when the router model is unreachable (network down, or the
// hardcoded classifier model was renamed/removed by Puter): does the latest user
// message look like an image request? Multilingual action triggers; on a hit we
// use the message text itself as the prompt, so generation still works instead of
// silently degrading to a text answer (the whole image feature vanishing quietly).
static bool lastUserImageHeuristic(const std::vector<Message>& history, std::string& outPrompt) {
    std::string text;
    for (auto it = history.rbegin(); it != history.rend(); ++it)
        if (it->role == "user") { text = it->text; break; }
    if (text.empty()) return false;
    std::string low = asciiLower(text);
    static const char* TRIGGERS[] = {
        "generate an image", "create an image", "make an image", "make a picture",
        "draw me", "draw a ", "draw an ", "an image of", "a picture of", "a photo of",
        "génère", "genère", "genere", "dessine", "dessin de", "une image de", "une photo de", "un logo de",
        "genera una imagen", "dibuja", "una imagen de",
        "erstelle ein bild", "zeichne", "ein bild von",
        "genera un'immagine", "disegna",
        "gere uma imagem", "desenha", "uma imagem de",
    };
    for (const char* t : TRIGGERS)
        if (low.find(t) != std::string::npos) { outPrompt = text; return true; }
    return false;
}

// Classifier: asks a small reliable model (gpt-5.4-nano) whether the user's turn
// is an image request, and if so extracts a vivid English prompt via a
// generate_image tool call. Worker-thread only (no uiText). A CLEAN "CHAT" verdict
// returns false; but if the classifier is UNREACHABLE (network / model removed) we
// fall back to lastUserImageHeuristic so the image feature can't silently vanish.
static bool classifyImageIntent(const Config& cfg, const std::vector<Message>& history,
                                std::string& outPrompt) {
    if (history.empty()) return false;
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    // The confirmation clause is deliberately conditional. Worded as a plain "a
    // 'yes' also counts", the router fired on a bare "oui" with nothing proposed
    // (6/6 on live probes) and drew a picture of the user's own words instead of
    // answering them. Requiring a visible offer scores 7/7 across the cases in
    // tests/run_live.sh, explicit multilingual requests included.
    static const char* SYS =
        "You are the image-intent router for a chat app. Read the whole conversation. "
        "If the user's LATEST message asks to create, generate, draw, make or render an image, "
        "picture, photo, logo, illustration or drawing, you MUST call generate_image with a "
        "vivid, self-contained English prompt describing exactly what to draw, resolving any "
        "references using the conversation. A bare confirmation such as 'yes', 'ok' or 'go "
        "ahead' counts as such a request ONLY when an assistant message visible in this "
        "conversation actually offered to create an image; if no such offer is visible, it is "
        "not a request. For ANY other message, do NOT call the tool; just reply with the "
        "single word CHAT.";
    static const char* TOOLS =
        "[{\"type\":\"function\",\"function\":{\"name\":\"generate_image\","
        "\"description\":\"Generate an image from a text prompt.\",\"parameters\":{\"type\":\"object\","
        "\"properties\":{\"prompt\":{\"type\":\"string\",\"description\":\"A vivid, self-contained English "
        "description of the image to draw\"}},\"required\":[\"prompt\"]}}}]";

    // Feed the last few turns so references like "yes, generate it" resolve to the
    // image actually discussed, instead of a generic hallucinated prompt.
    std::string body = std::string("{\"interface\":\"") + CHAT_INTERFACE + "\",\"driver\":\""
        + CHAT_DRIVER + "\",\"method\":\"complete\",\"args\":{";
    body += "\"model\":\"gpt-5.4-nano\",\"messages\":[";
    body += "{\"role\":\"system\",\"content\":\"" + jsonEscape(SYS) + "\"}";
    // Same shaping as the chat request: without it the retries left behind by a
    // failed turn arrive glued together, and the router reads gibberish.
    for (const Message& m : apiHistory(history, 6)) {
        std::string text = m.text;
        if (text.empty()) text = m.imagePath.empty() ? std::string() : std::string("[generated an image]");
        if (text.empty()) continue;
        std::string role = (m.role == "user") ? "user" : "assistant";
        body += ",{\"role\":\"" + role + "\",\"content\":\"" + jsonEscape(text) + "\"}";
    }
    body += "],\"tools\":" + std::string(TOOLS) + ",\"tool_choice\":\"auto\",\"max_tokens\":320}}";

    std::string response;
    std::string auth = "Authorization: Bearer " + cfg.token;
    curl_slist* headers = curl_slist_append(nullptr, auth.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
    curl_easy_setopt(curl, CURLOPT_URL, API_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");
    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (cc != CURLE_OK || status < 200 || status >= 300)
        return lastUserImageHeuristic(history, outPrompt);   // router unreachable/removed → keyword fallback
    if (response.find("\"tool_calls\"") == std::string::npos) return false;  // clean CHAT verdict
    std::string args = jsonStringValue(response, "arguments");   // -> {"prompt":"..."}
    std::string prompt = jsonStringValue(args, "prompt");
    if (prompt.empty()) return false;
    outPrompt = prompt;
    return true;
}

// Calls Puter's universal driver endpoint to generate an image, decodes the
// returned data-URL PNG and writes it under CONFIG_DIR/images. NB: /drivers/call
// answers HTTP 200 even on failure, so success lives in the body.
static bool generateImage(const Config& cfg, const std::string& prompt,
                          std::vector<unsigned char>& outBytes, NetError& code, std::string& apiDetail) {
    CURL* curl = curl_easy_init();
    if (!curl) { code = NetError::ClientInit; return false; }

    std::string driver = cfg.imageDriver.empty() ? std::string("openai-image-generation") : cfg.imageDriver;

    // The model is part of the selected engine, not derivable from the driver: two
    // engines can share a driver and differ only by model (OpenAI mini vs HD), so
    // it is stored alongside the driver in the config. Empty = driver's own default.
    const std::string& model = cfg.imageModel;

    std::string args = "{\"prompt\":\"" + jsonEscape(prompt) + "\"";
    if (!model.empty()) args += ",\"model\":\"" + jsonEscape(model) + "\"";
    args += "}";
    std::string body =
        "{\"interface\":\"puter-image-generation\",\"driver\":\"" + jsonEscape(driver) + "\","
        "\"method\":\"generate\",\"args\":" + args + "}";
    std::string response;
    std::string auth = "Authorization: Bearer " + cfg.token;
    curl_slist* headers = curl_slist_append(nullptr, auth.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
    curl_easy_setopt(curl, CURLOPT_URL, IMAGE_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);   // image gen can be slow
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");
    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    // One line per attempt so a misbehaving driver is diagnosable over nxlink.
    // body is truncated: a success carries a huge base64 data-URL. (This is how
    // replicate-image-generation was caught returning HTTP 500 after ~77 s.)
    printf("[IMG] driver=%s, curl=%d, status=%ld, body=%.180s\n",
           driver.c_str(), (int)cc, status, response.c_str());

    if (cc != CURLE_OK) { code = classifyError(0, cc); return false; }
    if (response.find("\"success\":true") == std::string::npos) {
        code = NetError::Rejected;
        apiDetail = extractApiError(response);
        return false;
    }
    // `result` is either an inline base64 data-URL (OpenAI, Gemini) or a plain
    // http(s) link to the image (xAI today). Handle both.
    std::string result = jsonStringValue(response, "result");
    std::string png;
    size_t mark = result.find("base64,");
    if (mark != std::string::npos) {
        png = base64Decode(result.substr(mark + 7));
    } else if (result.rfind("http", 0) == 0) {
        if (!httpGetBinary(result, png)) { code = NetError::BadResponse; return false; }
    } else {
        code = NetError::BadResponse; return false;
    }
    if (png.size() < 8) { code = NetError::BadResponse; return false; }

    // Hand the raw bytes back to the MAIN thread, which writes the file (Horizon
    // fsdev is not thread-safe — writing here races the main thread's saves).
    outBytes.assign(png.begin(), png.end());
    return true;
}

// Worker: route one user turn. Classify first; on image intent generate a
// picture, otherwise fall back to a normal chat completion. Mirrors requestThread.
static int SDLCALL smartThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    AppState* st = job->state;
    std::string imagePrompt;
    bool wantImage = classifyImageIntent(job->config, job->history, imagePrompt);

    std::string answer, apiDetail;
    std::vector<unsigned char> imageBytes;
    NetError code = NetError::None;
    bool ok = wantImage
        ? generateImage(job->config, imagePrompt, imageBytes, code, apiDetail)
        : callPuter(job->config, job->history, answer, code, apiDetail);
    {
        std::lock_guard<std::mutex> lock(st->resultMutex);
        st->resultText       = (ok && !wantImage) ? answer : std::string();
        st->resultImageBytes = (ok &&  wantImage) ? std::move(imageBytes) : std::vector<unsigned char>();
        st->resultError      = !ok;
        st->resultErrorCode = code;
        st->resultApiDetail = apiDetail;
        st->resultReady     = true;
    }
    st->busy.store(false);
    delete job;
    return 0;
}

// Core: run a smart request against an explicit history, routing the result to
// `convId`. `history` is taken by value (the worker gets its own copy).
static void startSmartRequestCore(AppState& state, std::vector<Message> history, const std::string& convId) {
    if (state.busy.exchange(true)) return;
    state.status = uiText(state.config, "ai_thinking");
    state.pendingConvId = convId;                  // route the answer back to this chat
    state.typingBorn    = SDL_GetTicks();          // anchor the typing-dots intro
    RequestJob* job = new RequestJob{&state, state.config, std::move(history)};
    preloadRequestImages(job->history, {});   // main-thread file reads (historical images)
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(
        smartThread, "puter-smart", 2 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.busy.store(false);
        std::lock_guard<std::mutex> lock(state.resultMutex);
        state.resultText.clear();
        state.resultImageBytes.clear();
        state.resultError     = true;
        state.resultErrorCode = NetError::ClientInit;
        state.resultApiDetail = SDL_GetError();
        state.resultReady     = true;
        return;
    }
    SDL_DetachThread(thread);
}

void startSmartRequest(AppState& state) {
    startSmartRequestCore(state, state.messages, state.conversationId);
}

void startSmartRequestFor(AppState& state, const std::string& convId) {
    // Run against the target conversation's own history (used when a voice result
    // lands after the user switched away). No-op if that conversation is gone.
    for (const auto& c : state.conversations)
        if (c.id == convId) { startSmartRequestCore(state, c.messages, convId); return; }
}

static size_t curlWriteBytes(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    auto* vec = static_cast<std::vector<unsigned char>*>(userdata);
    if (vec->size() + bytes > MAX_RESPONSE_BYTES) return 0;  // abort oversized transfer
    vec->insert(vec->end(), ptr, ptr + bytes);
    return bytes;
}

bool downloadQRCode(const std::string& ip, std::vector<unsigned char>& outBytes) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    
    std::string url = "https://api.qrserver.com/v1/create-qr-code/?size=256x256&data=http://" + ip + ":8080/";
    
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteBytes);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outBytes);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    // Verify the cert (default). These bytes are decoded by stb_image, so an
    // unverified connection would let an on-path attacker feed the decoder. Every
    // other HTTPS call here verifies by default and works, so the CA store is fine;
    // if the QR host ever fails verification the screen just falls back to the
    // manual pairing URL, which is always shown anyway.
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");

    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    
    curl_easy_cleanup(curl);
    return (cc == CURLE_OK && status == 200 && !outBytes.empty());
}
