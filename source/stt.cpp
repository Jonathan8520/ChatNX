#include "stt.h"
#include "constants.h"
#include "i18n.h"
#include "net.h"
#include "speech.h"

#include <SDL2/SDL.h>
#include <curl/curl.h>

#include <mutex>
#include <string>
#include <vector>

// ============================================================================
//  STT CLIENT — OVHcloud AI Endpoints Whisper, anonymous, multipart upload.
// ============================================================================

static size_t curlWriteSTT(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    auto* s = static_cast<std::string*>(userdata);
    if (s->size() + bytes > 1024 * 1024) return 0;   // a transcription is a few hundred bytes
    s->append(ptr, bytes);
    return bytes;
}

static int abortIfCancelled(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return netCancelled() ? 1 : 0;   // quitting: give up at once
}

// One OpenAI-style transcription request: the WAV as a file part plus the
// model, the language hint and the answer format. No key: anonymous callers
// get 2 requests per minute per connection.
static void postTranscription(const char* url, const std::vector<uint8_t>& wav, const std::string& language,
                              std::string& response, long& status, CURLcode& cc) {
    response.clear();
    status = 0;
    CURL* curl = curl_easy_init();
    if (!curl) { cc = CURLE_FAILED_INIT; return; }
    curl_mime* form = curl_mime_init(curl);
    curl_mimepart* part = curl_mime_addpart(form);
    curl_mime_name(part, "file");
    curl_mime_data(part, reinterpret_cast<const char*>(wav.data()), wav.size());
    curl_mime_filename(part, "speech.wav");
    curl_mime_type(part, "audio/wav");
    part = curl_mime_addpart(form);
    curl_mime_name(part, "model");
    curl_mime_data(part, OVH_STT_MODEL, CURL_ZERO_TERMINATED);
    if (!language.empty()) {
        part = curl_mime_addpart(form);
        curl_mime_name(part, "language");
        curl_mime_data(part, language.c_str(), CURL_ZERO_TERMINATED);
    }
    part = curl_mime_addpart(form);
    curl_mime_name(part, "response_format");
    curl_mime_data(part, "json", CURL_ZERO_TERMINATED);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteSTT);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/" APP_VERSION_STR);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abortIfCancelled);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    cc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_mime_free(form);
    curl_easy_cleanup(curl);
}

static int SDLCALL sttThread(void* userdata) {
    TranscriptionJob* job = static_cast<TranscriptionJob*>(userdata);
    const std::string language = sttLanguage(job->language);

    std::string response;
    long status = 0;
    CURLcode cc = CURLE_OK;
    postTranscription(OVH_STT_URL, job->wavData, language, response, status, cc);
    // The per-model host is the one that answered end to end; the documented
    // router is kept for the day that host moves (gone, or no longer resolves).
    if (cc == CURLE_COULDNT_RESOLVE_HOST || (cc == CURLE_OK && status == 404)) {
        printf("[STT] %s unavailable (curl=%d status=%ld), trying %s\n", OVH_STT_URL, (int)cc, status, OVH_STT_FALLBACK_URL);
        postTranscription(OVH_STT_FALLBACK_URL, job->wavData, language, response, status, cc);
    }

    // Worker thread: codes only, the main thread writes the localized text.
    NetError code = NetError::None;
    std::string text;
    if (cc != CURLE_OK)                     code = cc == CURLE_OPERATION_TIMEDOUT ? NetError::Timeout : NetError::Network;
    else if (status == 429)                 code = NetError::RateLimited;
    else if (status >= 500)                 code = NetError::ServerDown;
    else if (status < 200 || status >= 300) code = NetError::Rejected;
    else text = transcriptionText(response);   // empty: nothing intelligible was heard

    printf("[STT] curl=%d status=%ld text=%.80s body=%.120s\n", (int)cc, status, text.c_str(),
           code == NetError::None ? "" : response.c_str());
    {
        std::lock_guard<std::mutex> lock(job->state->sttMutex);
        job->state->sttResultText  = text;
        job->state->sttResultError = code != NetError::None;
        job->state->sttErrorCode   = code;
        job->state->sttResultReady = true;
    }
    job->state->sttBusy.store(false);
    delete job;
    return 0;
}

void startTranscription(AppState& state, std::vector<uint8_t> wavData) {
    if (state.sttBusy.exchange(true)) return;

    state.sttConvId      = state.conversationId;      // deliver the result to THIS chat, even if the user switches away
    state.sttConvCreated = state.conversationCreated;  // ...even if it was a brand-new empty chat that got discarded
    state.sttDropped     = false;

    TranscriptionJob* job = new TranscriptionJob{
        &state,
        state.config.language,
        std::move(wavData)
    };

    // 8 MB, not the 2 MB of the other network threads: in 1.x, dictation
    // crashed the console with 2 MB (stack overflow in the TLS upload), and
    // 8 MB is what was tested there. It is only held while transcribing.
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(sttThread, "stt-http", 8 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.sttBusy.store(false);
        std::lock_guard<std::mutex> lock(state.sttMutex);
        state.sttResultText.clear();
        state.sttResultError = true;
        state.sttErrorCode   = NetError::ClientInit;
        state.sttResultReady = true;
        return;
    }
    SDL_DetachThread(thread);
}
