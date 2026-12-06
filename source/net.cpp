#include "net.h"
#include "constants.h"
#include "history.h"
#include "i18n.h"
#include "json.h"
#include "kilo.h"
#include "catalog.h"
#include "imagegen.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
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
// (and reloaded by) the render thread, and touching them from a worker raced
// and crashed the app once. The main thread turns the code into text via
// netErrorText(). The chat path uses classifyFailure() (kilo.cpp), which also
// reads the gateway's error code.
static NetError classifyError(long status, CURLcode cc) {
    return classifyFailure(cc != CURLE_OK, cc == CURLE_OPERATION_TIMEDOUT, status, {}, false);
}

// Localizes a NetError. MAIN THREAD ONLY (see net.h). `apiDetail` is the
// service's own error text, appended in parentheses when present and short.
std::string netErrorText(const Config& cfg, NetError code, const std::string& apiDetail, int seconds) {
    if (code == NetError::ImageCooldown) {
        std::string msg = uiText(cfg, "image_cooldown");
        size_t at = msg.find("{n}");
        if (at != std::string::npos)
            msg.replace(at, 3, std::to_string(seconds > 0 ? seconds : IMAGE_COOLDOWN_SECONDS));
        return msg;
    }
    const char* key;
    switch (code) {
        case NetError::ClientInit:  key = "net_err_client";   break;
        case NetError::Network:     key = "net_err_network";  break;
        case NetError::Timeout:     key = "net_err_timeout";  break;
        case NetError::ServiceRefused: key = "net_err_refused"; break;
        case NetError::ModelNotFree: key = "model_not_free";  break;
        case NetError::RateLimited: key = "net_err_rate";     break;
        case NetError::ServerDown:  key = "net_err_server";   break;
        case NetError::BadResponse: key = "net_err_response"; break;
        case NetError::Rejected:
        case NetError::None:
        default:                    key = "net_err_rejected"; break;
    }
    std::string msg = uiText(cfg, key);
    if (!apiDetail.empty() && apiDetail.size() < 120) msg += " (" + apiDetail + ")";
    // A model the gateway renamed or removed comes back as a "rejected" with a
    // model-related detail. Point the user at the fix (pick another model)
    // instead of a dead end: free models come and go.
    if (code == NetError::Rejected && asciiLower(apiDetail).find("model") != std::string::npos) {
        msg += " ";
        msg += uiText(cfg, "net_err_model_hint");
    }
    return msg;
}

// Hard ceiling on any single HTTP response buffered in memory. Far above any
// legitimate payload (the model catalog is ~625 KB, an image ~100 KB) but bounds
// a hostile or runaway endpoint so it can't grow the buffer until
// std::bad_alloc → terminate.
static constexpr size_t MAX_RESPONSE_BYTES = 16 * 1024 * 1024;

static size_t curlWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    auto* s = static_cast<std::string*>(userdata);
    if (s->size() + bytes > MAX_RESPONSE_BYTES) return 0;  // short write aborts (CURLE_WRITE_ERROR)
    s->append(ptr, bytes);
    return bytes;
}

// The User-Agent every request sends: honest about what is calling.
static const char* USER_AGENT = "ChatNX/" APP_VERSION_STR;

static std::atomic<bool> g_netCancel{false};
void netCancelAll() { g_netCancel.store(true); }
bool netCancelled() { return g_netCancel.load(); }

// curl calls this during a transfer, about once a second at least; non-zero
// aborts it (CURLE_ABORTED_BY_CALLBACK).
static int abortIfCancelled(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return g_netCancel.load() ? 1 : 0;
}

static void allowCancel(CURL* curl) {
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abortIfCancelled);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
}

// One anonymous GET into a buffer, following redirects. Returns false only if
// curl could not even start; HTTP and transport outcomes are in status / cc,
// and the Retry-After header (seconds, 0 if absent) in *retryAfter if asked.
static bool httpGet(const std::string& url, std::string& out, long& status, CURLcode& cc,
                    long timeoutSeconds, long* retryAfter = nullptr) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    out.clear();
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
    allowCancel(curl);
    cc = curl_easy_perform(curl);
    status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    if (retryAfter) {
        curl_off_t seconds = 0;
        *retryAfter = curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &seconds) == CURLE_OK ? (long)seconds : 0;
    }
    curl_easy_cleanup(curl);
    return true;
}

// ---- Model catalog ---------------------------------------------------------

static int SDLCALL catalogThread(void* userdata) {
    AppState* state = static_cast<AppState*>(userdata);
    std::string body;
    long status = 0;
    CURLcode cc = CURLE_OK;
    ModelCatalog catalog;
    // ~625 KB: generous timeout, the app is usable meanwhile (cache or fallbacks).
    bool ok = httpGet(KILO_MODELS_URL, body, status, cc, 60) && cc == CURLE_OK && status == 200
           && parseModelCatalog(body, catalog);
    printf("[MODELS] curl=%d status=%ld bytes=%u -> %s, %u free\n", (int)cc, status,
           (unsigned)body.size(), ok ? "parsed" : "failed", (unsigned)catalog.models.size());
    {
        std::lock_guard<std::mutex> lock(state->catalogMutex);
        state->catalogFetched = std::move(catalog);
        state->catalogOk      = ok;
        state->catalogReady   = true;
    }
    state->catalogBusy.store(false);
    return 0;
}

void startCatalogFetch(AppState& state) {
    if (state.catalogBusy.exchange(true)) return;
    // Parsing 460 nested objects stays far from 2 MB of stack (cJSON is
    // iterative over arrays, recursive only per nesting level).
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(catalogThread, "models-http", 2 * 1024 * 1024, &state);
    if (!thread) { state.catalogBusy.store(false); return; }
    SDL_DetachThread(thread);
}

// ---- Chat request ----------------------------------------------------------

// One anonymous JSON POST. No Authorization header, on purpose: the services
// are used without an account, and there is no credential to leak. Returns
// false only if curl could not even start; HTTP and transport outcomes are in
// status / cc.
static bool postJson(const char* url, const std::string& body,
                     std::string& response, long& status, CURLcode& cc) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    response.clear();
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json; charset=utf-8");

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 90L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
    allowCancel(curl);

    cc = curl_easy_perform(curl);
    status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return true;
}

// What one chat request produced. Exactly one of answer / failure is set.
struct ChatOutcome {
    std::string answer;
    std::string imagePrompt;          // the model asked to draw this (generate_image tool call)
    NetError    code = NetError::None;
    std::string apiDetail;
    bool        modelReset = false;   // the user's model stopped being free; it was replaced by auto
    bool        modelPaid  = false;   // the refusal was PAID_MODEL_AUTH_REQUIRED (not free, or gone)
    std::string refusedBy;            // the model that refused that way: never asked again for this turn
};

// One chat completion against `model`, with the gateway's quirks handled:
// a 400 about temperature is replayed without it, and an empty answer gets one
// retry on another free model. The generate_image tool is offered to every
// model that accepts tools, so the same request answers or asks for a drawing.
// The retry never goes to a model in `avoid` (they already had this turn).
static void chatOnce(const Config& cfg, const ModelCatalog& catalog, const std::string& model,
                     const std::vector<Message>& turns, bool userPicked, ChatOutcome& out,
                     const std::vector<std::string>& avoid = {}) {
    std::string response;
    long status = 0;
    CURLcode cc = CURLE_OK;
    // One request to `to`. Some models accept only their default temperature
    // and hard-fail on ours. The set isn't knowable ahead of time and free
    // models come and go, so rather than carry a list that rots, let the
    // server tell us and replay once without the parameter.
    auto send = [&](const std::string& to) {
        bool tools = modelSupportsTools(catalog, to);
        if (!postJson(KILO_CHAT_URL, buildChatBody(cfg, to, turns, true, tools), response, status, cc))
            return false;
        if (cc == CURLE_OK && status == 400 && response.find("temperature") != std::string::npos)
            return postJson(KILO_CHAT_URL, buildChatBody(cfg, to, turns, false, tools), response, status, cc);
        return true;
    };
    // The exchange with `to` failed: say how (the error of THAT exchange).
    auto failed = [&](const std::string& to, bool picked) {
        if (cc == CURLE_OK && status >= 200 && status < 300) return false;
        out.code = classifyFailure(cc != CURLE_OK, cc == CURLE_OPERATION_TIMEDOUT, status, response, picked);
        if (cc == CURLE_OK) {
            out.apiDetail = extractApiError(response);
            out.modelPaid = extractApiErrorCode(response) == "PAID_MODEL_AUTH_REQUIRED";
            if (out.modelPaid) out.refusedBy = to;
        }
        printf("[CHAT] model=%s curl=%d status=%ld body=%.200s\n", to.c_str(), (int)cc, status, response.c_str());
        return true;
    };

    if (!send(model)) { out.code = NetError::ClientInit; return; }
    if (failed(model, userPicked)) return;

    ChatReply reply = readChatReply(response);
    if (reply.answer.empty() && reply.imagePrompt.empty()) {
        // Every free model reasons first; now and then one spends its whole
        // budget there and returns nothing. One retry on a different free
        // model, never the one that just failed. An image turn can only retry
        // on another model that reads images.
        std::vector<std::string> pool = carriesImage(turns) ? visionCandidates(catalog) : retryCandidates(catalog);
        pool.erase(std::remove(pool.begin(), pool.end(), model), pool.end());
        for (const std::string& id : avoid) pool.erase(std::remove(pool.begin(), pool.end(), id), pool.end());
        std::string other = retryModel(pool, extractResponseModel(response));
        printf("[CHAT] empty answer from %s, retrying on %s\n",
               extractResponseModel(response).c_str(), other.c_str());
        if (!other.empty()) {
            if (!send(other)) { out.code = NetError::ClientInit; return; }
            if (failed(other, false)) return;   // a limit or an outage, not "empty"
            reply = readChatReply(response);
        }
    }
    if (reply.answer.empty() && reply.imagePrompt.empty()) { out.code = NetError::BadResponse; return; }
    out.answer      = reply.answer;
    out.imagePrompt = reply.imagePrompt;
}

// The model a request goes to: a vision model when a screenshot travels with
// it (kilo-auto/free rejects any image), else the text model.
static std::string modelForTurns(const Config& cfg, const ModelCatalog& catalog,
                                 const std::vector<Message>& turns) {
    return carriesImage(turns) ? visionModelFor(catalog, cfg) : textModelFor(cfg);
}

static bool callChat(const Config& cfg, const ModelCatalog& catalog,
                     const std::vector<Message>& history, ChatOutcome& out) {
    const std::vector<Message> turns = apiHistory(history, 16);
    const std::string model = modelForTurns(cfg, catalog, turns);
    // Only the user's own pick can stop being free "for them"; a refusal of a
    // model we chose means the free service itself refused (ServiceRefused).
    const bool userPicked = userPickedModel(cfg) && model == cfg.model;
    const bool image = carriesImage(turns);
    chatOnce(cfg, catalog, model, turns, userPicked, out);
    // The model is no longer free (or gone). If it was the user's pick, say so
    // (the main thread resets the setting); either way still answer, with
    // ChatNX's own choice: the free router for text, and for a screenshot the
    // next model that reads images, never the one that just refused.
    if (out.code == NetError::ModelNotFree || (image && out.modelPaid)) {
        const bool reset = out.code == NetError::ModelNotFree;
        Config fallback = cfg;
        if (reset) fallback.model = MODEL_AUTO;
        // Neither the first model nor the one its empty-answer retry went to
        // and that refused is asked again.
        const std::vector<std::string> avoid = {model, out.refusedBy};
        std::string next = image ? nextVisionModel(catalog, avoid) : textModelFor(fallback);
        if (!next.empty()) {
            out = ChatOutcome{};
            chatOnce(fallback, catalog, next, turns, false, out, avoid);
        }
        out.modelReset = reset;
    }
    return out.code == NetError::None;
}

// MAIN THREAD ONLY: pre-read the one image the request will embed, so the
// worker never touches the filesystem (Horizon fsdev isn't thread-safe). Folds
// the current-turn image (if any) into the last user message, then loads the
// bytes of the latest user picture: apiHistory sends no other (older ones
// travel as a text note).
static void preloadRequestImages(std::vector<Message>& history, const std::string& currentImagePath) {
    if (!currentImagePath.empty() && !history.empty()) {
        Message& last = history.back();
        if (last.role == "user" && last.imagePath.empty()) last.imagePath = currentImagePath;
    }
    int i = latestUserImage(history);
    if (i >= 0 && history[i].imageData.empty() && !history[i].imagePath.empty())
        history[i].imageData = readFile(history[i].imagePath.c_str());
}

// ---- Image generation ------------------------------------------------------

// Fallback used ONLY when the chat request could not get through (transport
// failure or 5xx), so no model could decide: does the latest user message look
// like an image request? Multilingual action triggers; on a hit the message
// text itself is the prompt, so the drawing is still attempted instead of the
// whole image feature vanishing with the chat service.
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

// Draws `prompt` with Pollinations. Worker thread: returns the raw bytes for
// the MAIN thread to write (Horizon fsdev is not thread-safe). The service
// allows one picture per connection every IMAGE_COOLDOWN_SECONDS: a request
// that would land inside that window is not sent at all, and a 402 says how
// long to wait (Retry-After). Success is decided on HTTP 200 alone, then the
// magic bytes: a 402 asked with "Accept: image/*" comes back as a JPEG card
// saying "Free limit reached", so neither the content type nor the bytes may
// decide on their own.
static bool generateImage(AppState& st, const std::string& prompt, std::vector<unsigned char>& outBytes,
                          NetError& code, std::string& apiDetail, int& waitSeconds) {
    Uint32 now = SDL_GetTicks();
    int left = secondsUntil(now, st.nextImageAt.load());
    if (left > 0) { code = NetError::ImageCooldown; waitSeconds = left; return false; }

    // A new seed per picture: the service caches by URL, so the same prompt
    // twice would otherwise return the same image.
    unsigned seed = (unsigned)time(nullptr) ^ (now << 7);
    std::string url = pollinationsUrl(prompt, seed % 1000000000u);
    std::string body;
    long status = 0;
    long retryAfter = 0;
    CURLcode cc = CURLE_OK;
    if (!httpGet(url, body, status, cc, 120, &retryAfter)) { code = NetError::ClientInit; return false; }
    printf("[IMG] curl=%d status=%ld bytes=%u retry-after=%ld\n", (int)cc, status, (unsigned)body.size(), retryAfter);

    if (cc == CURLE_OK && (status == 402 || status == 429)) {
        // Over the free limit. Retry-After is the service's own count; without
        // one, assume the documented spacing.
        waitSeconds = retryAfter > 0 && retryAfter < 3600 ? (int)retryAfter : IMAGE_COOLDOWN_SECONDS;
        st.nextImageAt.store(SDL_GetTicks() + (Uint32)waitSeconds * 1000u);
        code = NetError::ImageCooldown;
        return false;
    }
    if (cc != CURLE_OK || status != 200) {
        code = classifyError(cc == CURLE_OK ? status : 0, cc);
        if (cc == CURLE_OK) apiDetail = extractApiError(body);
        return false;
    }
    if (extensionForImageBytes(body).empty()) { code = NetError::BadResponse; return false; }
    st.nextImageAt.store(SDL_GetTicks() + (Uint32)IMAGE_COOLDOWN_SECONDS * 1000u);
    outBytes.assign(body.begin(), body.end());
    return true;
}

// Worker: one user turn, one request. The model either answers or calls
// generate_image, and then the picture is drawn. Results are handed to the main
// thread, which writes files and builds the localized texts.
static int SDLCALL chatThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    AppState* st = job->state;
    ChatOutcome out;
    bool ok = callChat(job->config, job->catalog, job->history, out);
    std::string imagePrompt = out.imagePrompt;
    // The chat request did not get through at all (no network, timeout, the
    // gateway down): an explicit drawing request is still worth one attempt,
    // the image service being a different one.
    if (!ok && (out.code == NetError::Network || out.code == NetError::Timeout
                || out.code == NetError::ServerDown)
            && lastUserImageHeuristic(job->history, imagePrompt))
        printf("[CHAT] chat unreachable (%d), drawing from the keyword fallback\n", (int)out.code);

    std::vector<unsigned char> imageBytes;
    int waitSeconds = 0;
    const bool wantImage = !imagePrompt.empty();
    if (wantImage) {
        out.code = NetError::None;
        out.apiDetail.clear();
        ok = generateImage(*st, imagePrompt, imageBytes, out.code, out.apiDetail, waitSeconds);
    }
    // One result slot: if the main thread has not taken the previous one yet
    // (it does every frame), wait for it rather than overwrite it.
    for (;;) {
        std::unique_lock<std::mutex> lock(st->resultMutex);
        if (!st->resultReady) break;
        lock.unlock();
        SDL_Delay(10);
    }
    {
        std::lock_guard<std::mutex> lock(st->resultMutex);
        st->resultConvId     = job->convId;
        st->resultModel      = job->config.model;
        st->resultText       = (ok && !wantImage) ? out.answer : std::string();
        st->resultImageBytes = (ok &&  wantImage) ? std::move(imageBytes) : std::vector<unsigned char>();
        st->resultError      = !ok;
        st->resultErrorCode  = out.code;
        st->resultApiDetail  = out.apiDetail;
        st->resultModelReset = out.modelReset;
        st->resultWaitSeconds = waitSeconds;
        st->resultReady      = true;
        // Inside the lock: the main thread never sees the result without
        // `busy` already cleared, so a request it starts is never dropped.
        st->busy.store(false);
    }
    delete job;
    return 0;
}

// Runs one turn against an explicit history, routing the result to `convId`.
// `history` is taken by value (the worker gets its own copy); a non-empty
// `imagePath` is the screenshot attached to this very turn.
static void startChat(AppState& state, std::vector<Message> history, const std::string& convId,
                      const std::string& imagePath) {
    if (state.busy.exchange(true)) return;
    state.pendingConvId = convId;                  // route the answer back to this chat
    state.typingBorn    = SDL_GetTicks();          // fades the "writing" line in
    RequestJob* job = new RequestJob{&state, convId, state.config, std::move(history), state.catalog};
    preloadRequestImages(job->history, imagePath);   // main-thread file read
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(chatThread, "chat-http", 2 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.busy.store(false);
        std::lock_guard<std::mutex> lock(state.resultMutex);
        state.resultText.clear();
        state.resultImageBytes.clear();
        state.resultConvId    = convId;
        state.resultModel     = state.config.model;
        state.resultError     = true;
        state.resultErrorCode = NetError::ClientInit;
        state.resultApiDetail = SDL_GetError();
        state.resultReady     = true;
        return;
    }
    SDL_DetachThread(thread);
}

void startRequest(AppState& state, const std::string& imagePath) {
    startChat(state, state.messages, state.conversationId, imagePath);
}

void startSmartRequest(AppState& state) {
    startChat(state, state.messages, state.conversationId, {});
}

void startSmartRequestFor(AppState& state, const std::string& convId) {
    // Run against the target conversation's own history (used when a voice result
    // lands after the user switched away). No-op if that conversation is gone.
    for (const auto& c : state.conversations)
        if (c.id == convId) { startChat(state, c.messages, convId, {}); return; }
}
