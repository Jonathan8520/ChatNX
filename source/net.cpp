#include "net.h"
#include "constants.h"
#include "history.h"
#include "i18n.h"
#include "json.h"
#include "kilo.h"
#include "catalog.h"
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
// (and reloaded by) the render thread, and touching them from a worker raced
// and crashed the app once. The main thread turns the code into text via
// netErrorText(). The chat path uses classifyFailure() (kilo.cpp), which also
// reads the gateway's error code.
static NetError classifyError(long status, CURLcode cc) {
    return classifyFailure(cc != CURLE_OK, cc == CURLE_OPERATION_TIMEDOUT, status, {}, false);
}

// Localizes a NetError. MAIN THREAD ONLY (see net.h). `apiDetail` is the
// service's own error text, appended in parentheses when present and short.
std::string netErrorText(const Config& cfg, NetError code, const std::string& apiDetail) {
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

// One anonymous GET into a buffer, following redirects. Returns false only if
// curl could not even start; HTTP and transport outcomes are in status / cc.
static bool httpGet(const std::string& url, std::string& out, long& status, CURLcode& cc,
                    long timeoutSeconds) {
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
    cc = curl_easy_perform(curl);
    status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    return true;
}

// GET an image link (Puter drivers that answer with a URL instead of inline
// bytes). Success means a 2xx with something image-sized in it.
static bool httpGetBinary(const std::string& url, std::string& out) {
    long status = 0;
    CURLcode cc = CURLE_OK;
    return httpGet(url, out, status, cc, 60) && cc == CURLE_OK
        && status >= 200 && status < 300 && out.size() >= 8;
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
};

// One chat completion against `model`, with the gateway's quirks handled:
// a 400 about temperature is replayed without it, and an empty answer gets one
// retry on another free model. The generate_image tool is offered to every
// model that accepts tools, so the same request answers or asks for a drawing.
static void chatOnce(const Config& cfg, const ModelCatalog& catalog, const std::string& model,
                     const std::vector<Message>& turns, bool userPicked, ChatOutcome& out) {
    std::string response;
    long status = 0;
    CURLcode cc = CURLE_OK;
    auto send = [&](const std::string& to, bool temperature) {
        return postJson(KILO_CHAT_URL, buildChatBody(cfg, to, turns, temperature, modelSupportsTools(catalog, to)),
                        response, status, cc);
    };
    if (!send(model, true)) { out.code = NetError::ClientInit; return; }
    // Some models accept only their default temperature and hard-fail on ours.
    // The set isn't knowable ahead of time and free models come and go, so
    // rather than carry a list that rots, let the server tell us and replay
    // once without the parameter.
    if (cc == CURLE_OK && status == 400 && response.find("temperature") != std::string::npos)
        send(model, false);

    if (cc != CURLE_OK || status < 200 || status >= 300) {
        out.code = classifyFailure(cc != CURLE_OK, cc == CURLE_OPERATION_TIMEDOUT, status, response, userPicked);
        if (cc == CURLE_OK) out.apiDetail = extractApiError(response);
        printf("[CHAT] model=%s curl=%d status=%ld body=%.200s\n", model.c_str(), (int)cc, status, response.c_str());
        return;
    }

    ChatReply reply = readChatReply(response);
    if (reply.answer.empty() && reply.imagePrompt.empty()) {
        // Every free model reasons first; now and then one spends its whole
        // budget there and returns nothing. One retry on a different free
        // model, never the one that just failed. An image turn can only retry
        // on another model that reads images.
        std::vector<std::string> pool = carriesImage(turns) ? visionCandidates(catalog) : retryCandidates(catalog);
        pool.erase(std::remove(pool.begin(), pool.end(), model), pool.end());
        std::string other = retryModel(pool, extractResponseModel(response));
        printf("[CHAT] empty answer from %s, retrying on %s\n",
               extractResponseModel(response).c_str(), other.c_str());
        if (!other.empty() && send(other, true) && cc == CURLE_OK && status >= 200 && status < 300)
            reply = readChatReply(response);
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
    chatOnce(cfg, catalog, model, turns, userPicked, out);
    if (out.code == NetError::ModelNotFree) {
        // The model the user picked is no longer free. Say so (the main thread
        // resets the setting) and still answer, with ChatNX's own choice.
        Config fallback = cfg;
        fallback.model = MODEL_AUTO;
        out = ChatOutcome{};
        chatOnce(fallback, catalog, modelForTurns(fallback, catalog, turns), turns, false, out);
        out.modelReset = true;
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

// Calls Puter's universal driver endpoint to generate an image, decodes the
// returned data-URL PNG and writes it under CONFIG_DIR/images. NB: /drivers/call
// answers HTTP 200 even on failure, so success lives in the body.
static bool generateImage(const Config& cfg, const std::string& prompt,
                          std::vector<unsigned char>& outBytes, NetError& code, std::string& apiDetail) {
    CURL* curl = curl_easy_init();
    if (!curl) { code = NetError::ClientInit; return false; }

    (void)cfg;
    const std::string driver = "openai-image-generation";
    std::string args = "{\"prompt\":\"" + jsonEscape(prompt) + "\"}";
    std::string body =
        "{\"interface\":\"puter-image-generation\",\"driver\":\"" + jsonEscape(driver) + "\","
        "\"method\":\"generate\",\"args\":" + args + "}";
    std::string response;
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json; charset=utf-8");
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
    const bool wantImage = !imagePrompt.empty();
    if (wantImage) {
        out.code = NetError::None;
        out.apiDetail.clear();
        ok = generateImage(job->config, imagePrompt, imageBytes, out.code, out.apiDetail);
    }
    {
        std::lock_guard<std::mutex> lock(st->resultMutex);
        st->resultText       = (ok && !wantImage) ? out.answer : std::string();
        st->resultImageBytes = (ok &&  wantImage) ? std::move(imageBytes) : std::vector<unsigned char>();
        st->resultError      = !ok;
        st->resultErrorCode  = out.code;
        st->resultApiDetail  = out.apiDetail;
        st->resultModelReset = out.modelReset;
        st->resultReady      = true;
    }
    st->busy.store(false);
    delete job;
    return 0;
}

// Runs one turn against an explicit history, routing the result to `convId`.
// `history` is taken by value (the worker gets its own copy); a non-empty
// `imagePath` is the screenshot attached to this very turn.
static void startChat(AppState& state, std::vector<Message> history, const std::string& convId,
                      const std::string& imagePath) {
    if (state.busy.exchange(true)) return;
    state.status = uiText(state.config, "ai_thinking");
    state.pendingConvId = convId;                  // route the answer back to this chat
    state.typingBorn    = SDL_GetTicks();          // anchor the typing-dots intro
    RequestJob* job = new RequestJob{&state, state.config, std::move(history), state.catalog};
    preloadRequestImages(job->history, imagePath);   // main-thread file read
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(chatThread, "chat-http", 2 * 1024 * 1024, job);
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
