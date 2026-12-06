#include "kilo.h"
#include "constants.h"
#include "json.h"
#include "util.h"

#include <algorithm>

std::string textModelFor(const Config& cfg) {
    return userPickedModel(cfg) ? cfg.model : std::string(TEXT_MODEL_AUTO);
}

bool userPickedModel(const Config& cfg) {
    return !cfg.model.empty() && cfg.model != MODEL_AUTO;
}

// Human-readable name for a language code (e.g. "fr" -> "Français"), falling
// back to the raw code. Pure lookup over the constexpr LANGUAGES table, so it is
// safe to call from the network worker thread (no shared mutable state).
static std::string languageName(const std::string& code) {
    for (int i = 0; i < LANGUAGE_COUNT; ++i)
        if (code == LANGUAGES[i].code) return LANGUAGES[i].name;
    return code;
}

// Honest about what the app is (a homebrew using free models through Kilo
// Gateway, not an official service) and tailored to the display constraints
// (plain text, narrow screen). The renderer can't display Markdown, so we ask
// the model to avoid it. The language is given by name and ISO code (small
// models follow a bare code less reliably), and we state the app's hard limits
// so the model doesn't claim capabilities it lacks. Drawing is described by the
// tool rules alone (IMAGE_TOOL_RULES): the 1.x line "image generation IS
// available, never say you cannot" made some free models draw on a bare "oui"
// and describe instead of drawing after an accepted offer (live, 2026-12-06).
std::string systemPrompt(const Config& cfg) {
    return std::string(
        "You are the assistant inside ChatNX, an unofficial homebrew app running on a "
        "Nintendo Switch and using free AI models through Kilo Gateway. You are not a Nintendo product. "
        "Reply only in ") + languageName(cfg.language) + " (ISO code \"" + cfg.language + "\"). "
        "Be concise and practical — the screen is small. "
        "You cannot browse the web or access real-time information; if asked to do so, say so "
        "briefly instead of pretending. "
        "Use plain text only: no Markdown, no code fences, no asterisks, no headings.";
}

// From the 1.x image router, measured live on kilo-auto/free (2026-12-06).
// The confirmation clause is deliberately conditional and kept word for word:
// worded as a plain "a 'yes' also counts", it fired on a bare "oui" with
// nothing proposed (6/6 live probes) and drew a picture of the user's own
// words. The router's opening line ("You are the image-intent router") and its
// closing "reply with the single word CHAT" are gone: appended to the chat
// prompt as they were, ordinary questions and a bare "oui" got "CHAT" as their
// answer (4/4). With the last sentence below instead, and without the old
// "image generation IS available" line in the chat prompt: 88/88 correct over
// 9 cases (drawing requests in 3 languages, accepted offer, bare "oui", "ok",
// "merci", questions), against 29/32 with that line.
const char* const IMAGE_TOOL_RULES =
    "Read the whole conversation. "
    "If the user's LATEST message asks to create, generate, draw, make or render an image, "
    "picture, photo, logo, illustration or drawing, you MUST call generate_image with a "
    "vivid, self-contained English prompt describing exactly what to draw, resolving any "
    "references using the conversation. A bare confirmation such as 'yes', 'ok' or 'go "
    "ahead' counts as such a request ONLY when an assistant message visible in this "
    "conversation actually offered to create an image; if no such offer is visible, it is "
    "not a request. For ANY other message, do NOT call the tool; just answer it normally.";

static const char* const IMAGE_TOOL =
    "[{\"type\":\"function\",\"function\":{\"name\":\"generate_image\","
    "\"description\":\"Generate an image from a text prompt.\",\"parameters\":{\"type\":\"object\","
    "\"properties\":{\"prompt\":{\"type\":\"string\",\"description\":\"A vivid, self-contained English "
    "description of the image to draw\"}},\"required\":[\"prompt\"]}}}]";

static std::string imageMime(const Message& m) {
    // The bytes decide, not the file name: a screenshot is a JPEG, a generated
    // image may be either.
    const std::string& d = m.imageData;
    if (d.size() >= 4 && (unsigned char)d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G')
        return "image/png";
    return "image/jpeg";
}

std::string buildChatBody(const Config& cfg, const std::string& model,
                          const std::vector<Message>& turns, bool withTemperature, bool withTools) {
    std::string system = systemPrompt(cfg);
    if (withTools) system += std::string(" ") + IMAGE_TOOL_RULES;
    std::string body = "{\"model\":\"" + jsonEscape(model) + "\",\"messages\":[";
    body += "{\"role\":\"system\",\"content\":\"" + jsonEscape(system) + "\"}";
    for (const Message& m : turns) {
        body += ",{\"role\":\"" + jsonEscape(m.role) + "\",\"content\":";
        if (!m.imageData.empty() && m.role == "user") {
            // OpenAI image_url form with an inline data-URL: the one shape every
            // vision model behind the gateway accepts.
            body += "[";
            if (!m.text.empty())
                body += "{\"type\":\"text\",\"text\":\"" + jsonEscape(m.text) + "\"},";
            body += "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" + imageMime(m)
                  + ";base64," + base64Encode(m.imageData) + "\"}}]";
        } else {
            // Never emit empty content: providers reject a message with none, and
            // a generated-image assistant turn carries only an imagePath (no text).
            std::string content = m.text;
            if (content.empty())
                content = m.imagePath.empty() ? " " : "[generated an image]";
            body += "\"" + jsonEscape(content) + "\"";
        }
        body += "}";
    }
    body += "],\"max_tokens\":2000,\"reasoning\":{\"effort\":\"low\"},\"include_reasoning\":false";
    if (withTemperature) body += ",\"temperature\":0.4";
    if (withTools) body += std::string(",\"tools\":") + IMAGE_TOOL + ",\"tool_choice\":\"auto\"";
    body += "}";
    return body;
}

ChatReply readChatReply(const std::string& response) {
    ChatReply reply;
    std::string name, args;
    if (extractToolCall(response, name, args) && name == "generate_image")
        reply.imagePrompt = jsonObjectString(args, "prompt");
    if (reply.imagePrompt.empty())
        reply.answer = cleanAssistantText(extractChatContent(response));
    return reply;
}

NetError classifyFailure(bool transportFailed, bool timedOut, long status,
                         const std::string& body, bool userPicked) {
    if (transportFailed) return timedOut ? NetError::Timeout : NetError::Network;
    if (extractApiErrorCode(body) == "PAID_MODEL_AUTH_REQUIRED")
        return userPicked ? NetError::ModelNotFree : NetError::ServiceRefused;
    if (status == 401 || status == 403) return NetError::ServiceRefused;
    if (status == 429)                  return NetError::RateLimited;
    if (status >= 500)                  return NetError::ServerDown;
    return NetError::Rejected;
}

std::string retryModel(const std::vector<std::string>& candidates, const std::string& answeredBy) {
    for (const std::string& id : candidates)
        if (!id.empty() && id != answeredBy && id != TEXT_MODEL_AUTO) return id;
    return {};
}

std::string cleanAssistantText(const std::string& text) {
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
