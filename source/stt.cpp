#include "stt.h"
#include "constants.h"
#include "i18n.h"
#include "json.h"
#include "util.h"

#include <SDL2/SDL.h>
#include <curl/curl.h>

#include <mutex>
#include <string>
#include <vector>

// ============================================================================
//  STT CLIENT — call puter-speech2txt driver via drivers/call.
// ============================================================================

// TranscriptionJob is declared in types.h.
// base64Encode() comes from util.h (byte-safe: casts each char to unsigned).

static size_t curlWriteSTT(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    auto* s = static_cast<std::string*>(userdata);
    if (s->size() + bytes > 16 * 1024 * 1024) return 0;  // abort a runaway response
    s->append(ptr, bytes);
    return bytes;
}

static int SDLCALL sttThread(void* userdata) {
    TranscriptionJob* job = static_cast<TranscriptionJob*>(userdata);

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::lock_guard<std::mutex> lock(job->state->sttMutex);
        job->state->sttResultText  = "HTTPS client unavailable.";
        job->state->sttResultError = true;
        job->state->sttResultReady = true;
        job->state->sttBusy.store(false);
        delete job;
        return 0;
    }

    std::string response;
    std::string auth = "Authorization: Bearer " + job->token;

    // Encode audio to base64 Data URL
    std::string audioB64 = "data:audio/wav;base64," +
        base64Encode(std::string(job->wavData.begin(), job->wavData.end()));

    // Whisper expects ISO 639-1 codes; our codes are already in that format
    // except zh-CN / zh-TW which Whisper maps to "zh".
    std::string langHint = job->language;
    if (langHint.size() > 2 && langHint[2] == '-') langHint = langHint.substr(0, 2);

    // Build JSON payload for drivers/call
    std::string jsonBody = "{\"interface\":\"puter-speech2txt\",\"service\":\"openai-speech2txt\",\"method\":\"transcribe\",\"args\":{";
    jsonBody += "\"file\":\"" + audioB64 + "\"";
    if (!langHint.empty()) {
        jsonBody += ",\"language\":\"" + langHint + "\"";
    }
    jsonBody += "}}";

    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, auth.c_str());
    headers = curl_slist_append(headers, "Content-Type: text/plain;actually=json");

    // Puter drivers endpoint
    std::string driverUrl = "https://api.puter.com/drivers/call";

    curl_easy_setopt(curl, CURLOPT_URL, driverUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, jsonBody.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)jsonBody.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteSTT);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatNX/2.0");

    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    std::string text;
    bool ok = false;

    if (cc != CURLE_OK) {
        text = std::string("Network error: ") + curl_easy_strerror(cc);
    } else if (status < 200 || status >= 300) {
        text = extractApiError(response);
        if (text.empty()) text = "Puter STT HTTP error " + std::to_string(status);
    } else {
        // Parse {"success":true,"result":{"text":"..."}} response
        text = jsonStringValue(response, "text");
        if (!text.empty()) {
            ok = true;
        } else {
            // Check for error inside success=false payload
            text = jsonStringValue(response, "message");
            if (text.empty()) text = "Could not parse transcription response.";
        }
    }

    printf("[STT] %s — status=%ld, text=%s\n", ok ? "OK" : "FAIL", status,
           text.substr(0, 80).c_str());

    {
        std::lock_guard<std::mutex> lock(job->state->sttMutex);
        job->state->sttResultText  = text;
        job->state->sttResultError = !ok;
        job->state->sttResultReady = true;
    }
    job->state->sttBusy.store(false);
    delete job;
    return 0;
}

void startTranscription(AppState& state, std::vector<uint8_t> wavData) {
    if (state.sttBusy.exchange(true)) return;

    state.status = uiText(state.config, "mic_transcribing");
    state.sttConvId      = state.conversationId;      // deliver the result to THIS chat, even if the user switches away
    state.sttConvCreated = state.conversationCreated;  // ...even if it was a brand-new empty chat that got discarded

    TranscriptionJob* job = new TranscriptionJob{
        &state,
        state.config.token,
        state.config.language,
        std::move(wavData)
    };

    SDL_Thread* thread = SDL_CreateThreadWithStackSize(
        sttThread, "stt-http", 8 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.sttBusy.store(false);
        std::lock_guard<std::mutex> lock(state.sttMutex);
        state.sttResultText  = std::string("Failed to start STT: ") + SDL_GetError();
        state.sttResultError = true;
        state.sttResultReady = true;
        return;
    }
    SDL_DetachThread(thread);
}
