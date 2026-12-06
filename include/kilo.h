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
// plain text only. Drawing is left to the tool rules.
std::string systemPrompt(const Config& cfg);

// The rules appended to the system prompt when the generate_image tool is
// offered: when to call it, and above all when NOT to.
extern const char* const IMAGE_TOOL_RULES;

// The whole POST body for /chat/completions. `turns` must already be shaped
// (apiHistory). A user turn whose imageData is set is sent with that image as
// an OpenAI image_url data-URL part. Every free model is a reasoning model: a
// small max_tokens is spent on reasoning and leaves an empty answer, so the
// budget is 2000 with low effort, and the reasoning text is not sent back.
//
// withTools offers the generate_image tool (tool_choice auto) and appends
// IMAGE_TOOL_RULES to the system prompt: ONE request both answers and decides
// whether the turn is a drawing request (a tool call carries the prompt).
std::string buildChatBody(const Config& cfg, const std::string& model,
                          const std::vector<Message>& turns, bool withTemperature,
                          bool withTools = false);

// What a successful (2xx) completion asks the app to do: show an answer, or
// draw (a generate_image tool call with a non-empty prompt). The tool call wins
// when a model sends both. Both empty means an empty answer.
struct ChatReply {
    std::string answer;        // cleaned for the plain-text renderer
    std::string imagePrompt;   // set: draw this instead of answering
};
ChatReply readChatReply(const std::string& response);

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
