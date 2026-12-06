#pragma once
#include "types.h"
#include <string>
#include <vector>

// ============================================================================
//  KILO GATEWAY — request bodies and response classification for the chat API.
//
//  Pure logic: no curl, no threads, no filesystem, no uiText(). net.cpp does
//  the HTTP; everything that decides WHAT is sent and HOW an answer is read
//  lives here, so tests/ can check it on the host against real payloads.
//
//  The gateway is OpenAI-compatible and anonymous: free models only, no
//  Authorization header, limited per IP (see PLAN-2.0.0.md, "Verified facts").
// ============================================================================

// The model a text turn goes to: kilo-auto/free for "auto", else the user's pick.
std::string textModelFor(const Config& cfg);

// True when cfg.model is the user's own pick rather than "auto".
bool userPickedModel(const Config& cfg);

// The system prompt: who the assistant is, the reply language (name + ISO code),
// plain text only, and that image generation IS available.
std::string systemPrompt(const Config& cfg);

// The whole POST body for /chat/completions. `turns` must already be shaped
// (apiHistory). A user turn whose imageData is set is sent with that image as
// an OpenAI image_url data-URL part. Every free model is a reasoning model: a
// small max_tokens is spent on reasoning and leaves an empty answer, so the
// budget is 2000 with low effort, and the reasoning text is not sent back.
std::string buildChatBody(const Config& cfg, const std::string& model,
                          const std::vector<Message>& turns, bool withTemperature);

// Error classification for one finished exchange (worker-thread safe).
// transportFailed/timedOut describe curl; status and body the HTTP answer.
// A PAID_MODEL_AUTH_REQUIRED on a model the user picked means that model
// stopped being free (ModelNotFree); on our own automatic choice it means the
// free service itself refused us (ServiceRefused).
NetError classifyFailure(bool transportFailed, bool timedOut, long status,
                         const std::string& body, bool userPicked);

// A second free text model to try once when the first answer came back empty:
// the first candidate that is neither the router nor the model that answered.
// "" when there is none.
std::string retryModel(const std::vector<std::string>& candidates, const std::string& answeredBy);

// Strips residual Markdown (bold, inline code, heading marks): the chat
// renderer shows plain text and the models do not always obey the prompt.
std::string cleanAssistantText(const std::string& text);
