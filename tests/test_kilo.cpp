// What ChatNX sends to Kilo Gateway, and how it reads a failed exchange. The
// request body is parsed back with cJSON, so a malformed body (the one bug that
// turns every message into a 400) fails here instead of on the console.
#include "check.h"
#include "suites.h"
#include "kilo.h"
#include "constants.h"
#include "cJSON.h"

using check::is;
using check::bytes;

// Real kilo-auto/free answers captured on 2026-12-06: a plain answer and a
// generate_image tool call (content null, prompt in the arguments string).
static const char* REAL_ANSWER = R"JSON({"id":"gen_01M94BZ6N3JKHTB0TTXVRS9BE7","object":"chat.completion","created":1796516846,"model":"reflection/beam-contributor","choices":[{"index":0,"message":{"role":"assistant","content":"La capitale du Japon est Tokyo."},"logprobs":null,"finish_reason":"stop"}],"usage":{"prompt_tokens":72,"completion_tokens":73,"total_tokens":145,"cost":0,"is_byok":false,"prompt_tokens_details":{"cached_tokens":0,"audio_tokens":0,"video_tokens":0},"cost_details":{"upstream_inference_cost":0,"upstream_inference_prompt_cost":0,"upstream_inference_completions_cost":0},"completion_tokens_details":{"reasoning_tokens":63,"image_tokens":0},"cache_creation_input_tokens":0},"system_fingerprint":"fp_wfdrgow6p1","generationId":"gen_01M94BZ6N3JKHTB0TTXVRS9BE7"})JSON";
static const char* REAL_TOOL_CALL = R"JSON({"id":"gen_01M94BZCM7B1DNHF5BQT4PV720","object":"chat.completion","created":1796516854,"model":"reflection/beam-contributor","choices":[{"index":0,"message":{"role":"assistant","content":null,"tool_calls":[{"id":"call-43da0707-daf8-4f88-bdab-b40e28cdc33a","type":"function","function":{"name":"generate_image","arguments":"{\"prompt\": \"A duck wearing full medieval knight armor, standing upright in a heroic pose, shiny steel plates with intricate engravings, feathered crest on the helmet, small shield and sword, dramatic lighting, fantasy illustration style, high detail\"}"}}]},"logprobs":null,"finish_reason":"tool_calls"}],"usage":{"prompt_tokens":248,"completion_tokens":134,"total_tokens":382,"cost":0,"is_byok":false,"prompt_tokens_details":{"cached_tokens":192,"audio_tokens":0,"video_tokens":0},"cost_details":{"upstream_inference_cost":0,"upstream_inference_prompt_cost":0,"upstream_inference_completions_cost":0},"completion_tokens_details":{"reasoning_tokens":73,"image_tokens":0},"cache_creation_input_tokens":0},"system_fingerprint":"fp_9lie9mnlt4","generationId":"gen_01M94BZCM7B1DNHF5BQT4PV720"})JSON";

static Message turn(const char* role, const std::string& text, const std::string& image = "") {
    Message m;
    m.role = role;
    m.text = text;
    m.imageData = image;
    return m;
}

// The string at body.messages[index].content, or "" if it is not a string.
static std::string contentAt(cJSON* root, int index) {
    cJSON* msgs = cJSON_GetObjectItemCaseSensitive(root, "messages");
    cJSON* c = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(msgs, index), "content");
    return cJSON_IsString(c) ? c->valuestring : "";
}

int run_kilo() {
    check::reset();
    Config cfg;
    cfg.language = "fr";

    check::section("model choice");
    is("auto -> kilo-auto/free", textModelFor(cfg) == "kilo-auto/free");
    is("auto is not a user pick", !userPickedModel(cfg));
    {
        Config picked = cfg;
        picked.model = "nvidia/nemotron-3-ultra-550b-a55b:free";
        is("user pick is sent as-is", textModelFor(picked) == picked.model);
        is("user pick is a user pick", userPickedModel(picked));
        Config empty = cfg;
        empty.model.clear();
        is("empty model -> router", textModelFor(empty) == "kilo-auto/free");
    }

    check::section("buildChatBody - text turns");
    {
        std::vector<Message> turns = {turn("user", "Quelle est la capitale du Japon ?"),
                                      turn("assistant", "Tokyo."),
                                      turn("user", "Et \"celle\" de la France ?\n")};
        std::string body = buildChatBody(cfg, "kilo-auto/free", turns, true);
        cJSON* root = cJSON_Parse(body.c_str());
        is("body is valid JSON", root != nullptr, body.substr(0, 120));
        cJSON* model = cJSON_GetObjectItemCaseSensitive(root, "model");
        is("model field", cJSON_IsString(model) && std::string(model->valuestring) == "kilo-auto/free");
        cJSON* msgs = cJSON_GetObjectItemCaseSensitive(root, "messages");
        is("system + 3 turns", cJSON_GetArraySize(msgs) == 4);
        std::string sys = contentAt(root, 0);
        is("system prompt names the gateway", sys.find("Kilo Gateway") != std::string::npos);
        is("system prompt names the language", sys.find("Fran") != std::string::npos
                                                && sys.find("\"fr\"") != std::string::npos, sys);
        is("system prompt asks for plain text", sys.find("plain text") != std::string::npos);
        is("quotes and newline round-trip", contentAt(root, 3) == "Et \"celle\" de la France ?\n");
        cJSON* mt = cJSON_GetObjectItemCaseSensitive(root, "max_tokens");
        is("max_tokens 2000 (reasoning budget)", cJSON_IsNumber(mt) && mt->valueint == 2000);
        cJSON* effort = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(root, "reasoning"), "effort");
        is("reasoning effort low", cJSON_IsString(effort) && std::string(effort->valuestring) == "low");
        is("reasoning text not returned",
           cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "include_reasoning")));
        cJSON* t = cJSON_GetObjectItemCaseSensitive(root, "temperature");
        is("temperature when asked", cJSON_IsNumber(t) && t->valuedouble > 0.39 && t->valuedouble < 0.41);
        cJSON_Delete(root);

        std::string bare = buildChatBody(cfg, "kilo-auto/free", turns, false);
        cJSON* r2 = cJSON_Parse(bare.c_str());
        is("no temperature on the replay",
           r2 && !cJSON_GetObjectItemCaseSensitive(r2, "temperature"));
        cJSON_Delete(r2);
    }

    check::section("buildChatBody - never empty content");
    {
        Message gen = turn("assistant", "");
        gen.imagePath = "sdmc:/config/ChatNX/images/gen.jpg";
        std::vector<Message> turns = {turn("user", ""), gen, turn("user", "merci")};
        cJSON* root = cJSON_Parse(buildChatBody(cfg, "m/x", turns, false).c_str());
        is("empty user text -> a space", contentAt(root, 1) == " ");
        is("generated image turn -> placeholder", contentAt(root, 2) == "[generated an image]");
        cJSON_Delete(root);
    }

    check::section("buildChatBody - image parts");
    {
        std::string jpeg = bytes({0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F'});
        std::string png  = bytes({0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A});
        std::vector<Message> turns = {turn("user", "Traduis ce texte", jpeg)};
        cJSON* root = cJSON_Parse(buildChatBody(cfg, "nvidia/nemotron-3.5-super-vl:free", turns, false).c_str());
        is("image body is valid JSON", root != nullptr);
        cJSON* content = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root, "messages"), 1), "content");
        is("content is an array of parts", cJSON_IsArray(content) && cJSON_GetArraySize(content) == 2);
        cJSON* text = cJSON_GetArrayItem(content, 0);
        is("first part is the text",
           std::string(cJSON_GetObjectItemCaseSensitive(text, "type")->valuestring) == "text");
        cJSON* url = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(content, 1), "image_url"), "url");
        std::string u = cJSON_IsString(url) ? url->valuestring : "";
        is("JPEG bytes -> data:image/jpeg;base64", u.rfind("data:image/jpeg;base64,", 0) == 0, u.substr(0, 40));
        cJSON_Delete(root);

        std::vector<Message> pturns = {turn("user", "", png)};
        root = cJSON_Parse(buildChatBody(cfg, "m/x", pturns, false).c_str());
        content = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root, "messages"), 1), "content");
        is("no text -> image part only", cJSON_IsArray(content) && cJSON_GetArraySize(content) == 1);
        url = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(content, 0), "image_url"), "url");
        u = cJSON_IsString(url) ? url->valuestring : "";
        is("PNG bytes -> data:image/png;base64", u.rfind("data:image/png;base64,", 0) == 0, u.substr(0, 40));
        cJSON_Delete(root);

        // Image bytes on an assistant turn are never sent: only user turns carry pictures.
        Message a = turn("assistant", "ok", jpeg);
        std::vector<Message> aturns = {a};
        root = cJSON_Parse(buildChatBody(cfg, "m/x", aturns, false).c_str());
        is("assistant image bytes ignored", contentAt(root, 1) == "ok");
        cJSON_Delete(root);
    }

    check::section("buildChatBody - generate_image tool");
    {
        std::vector<Message> turns = {turn("user", "Dessine-moi un canard en armure")};
        cJSON* root = cJSON_Parse(buildChatBody(cfg, "kilo-auto/free", turns, true, true).c_str());
        is("tool body is valid JSON", root != nullptr);
        cJSON* tools = cJSON_GetObjectItemCaseSensitive(root, "tools");
        cJSON* fn = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(tools, 0), "function");
        cJSON* name = cJSON_GetObjectItemCaseSensitive(fn, "name");
        is("one tool: generate_image", cJSON_GetArraySize(tools) == 1 && cJSON_IsString(name)
           && std::string(name->valuestring) == "generate_image");
        cJSON* req = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(fn, "parameters"), "required");
        is("prompt is required", cJSON_GetArraySize(req) == 1
           && std::string(cJSON_GetArrayItem(req, 0)->valuestring) == "prompt");
        cJSON* choice = cJSON_GetObjectItemCaseSensitive(root, "tool_choice");
        is("tool_choice auto", cJSON_IsString(choice) && std::string(choice->valuestring) == "auto");
        std::string sys = contentAt(root, 0);
        // The clause that stops a bare "oui" from drawing, word for word.
        is("conditional confirmation clause kept verbatim",
           sys.find("A bare confirmation such as 'yes', 'ok' or 'go ahead' counts as such a request ONLY "
                    "when an assistant message visible in this conversation actually offered to create an "
                    "image; if no such offer is visible, it is not a request.") != std::string::npos);
        is("ordinary messages get a normal answer",
           sys.find("just answer it normally") != std::string::npos);
        // Appended to the chat prompt, this sentence made the model answer
        // ordinary questions with the word CHAT.
        is("no 'single word CHAT' instruction", sys.find("CHAT.") == std::string::npos
           && sys.find("image-intent router") == std::string::npos);
        is("chat prompt still first", sys.rfind("You are the assistant inside ChatNX", 0) == 0);
        cJSON_Delete(root);

        root = cJSON_Parse(buildChatBody(cfg, "kilo-auto/free", turns, true, false).c_str());
        is("no tools when not asked", !cJSON_GetObjectItemCaseSensitive(root, "tools")
           && !cJSON_GetObjectItemCaseSensitive(root, "tool_choice")
           && contentAt(root, 0).find("generate_image") == std::string::npos);
        cJSON_Delete(root);
    }

    check::section("readChatReply");
    {
        ChatReply a = readChatReply(REAL_ANSWER);
        is("real answer", a.answer == "La capitale du Japon est Tokyo." && a.imagePrompt.empty(), a.answer);
        ChatReply t = readChatReply(REAL_TOOL_CALL);
        is("real tool call -> draw", t.imagePrompt.rfind("A duck wearing full medieval knight armor", 0) == 0
           && t.answer.empty(), t.imagePrompt);
        ChatReply both = readChatReply(R"({"choices":[{"message":{"content":"Here it is!","tool_calls":[{"type":"function","function":{"name":"generate_image","arguments":"{\"prompt\":\"a red fox\"}"}}]}}]})");
        is("tool call wins over content", both.imagePrompt == "a red fox" && both.answer.empty());
        ChatReply noPrompt = readChatReply(R"({"choices":[{"message":{"content":"Sure.","tool_calls":[{"type":"function","function":{"name":"generate_image","arguments":"{}"}}]}}]})");
        is("tool call without prompt -> the content", noPrompt.imagePrompt.empty() && noPrompt.answer == "Sure.");
        ChatReply other = readChatReply(R"({"choices":[{"message":{"content":"ok","tool_calls":[{"type":"function","function":{"name":"web_search","arguments":"{\"prompt\":\"x\"}"}}]}}]})");
        is("unknown tool ignored", other.imagePrompt.empty() && other.answer == "ok");
        ChatReply empty = readChatReply(R"({"choices":[{"message":{"content":""}}]})");
        is("empty answer stays empty", empty.answer.empty() && empty.imagePrompt.empty());
        is("markdown cleaned", readChatReply(R"({"choices":[{"message":{"content":"**Tokyo**"}}]})").answer == "Tokyo");
    }

    check::section("classifyFailure");
    const std::string paid = R"({"error":{"code":"PAID_MODEL_AUTH_REQUIRED","message":"You need to sign in to use this model."}})";
    is("no connection", classifyFailure(true, false, 0, "", false) == NetError::Network);
    is("timeout", classifyFailure(true, true, 0, "", false) == NetError::Timeout);
    is("401 -> service refused", classifyFailure(false, false, 401, "{}", false) == NetError::ServiceRefused);
    is("403 -> service refused", classifyFailure(false, false, 403, "", false) == NetError::ServiceRefused);
    is("paid on our auto choice -> service refused",
       classifyFailure(false, false, 401, paid, false) == NetError::ServiceRefused);
    is("paid on the user's pick -> model not free",
       classifyFailure(false, false, 401, paid, true) == NetError::ModelNotFree);
    is("429 -> rate limited", classifyFailure(false, false, 429, "", false) == NetError::RateLimited);
    is("502 -> server down", classifyFailure(false, false, 502, "", false) == NetError::ServerDown);
    is("400 -> rejected", classifyFailure(false, false, 400, "", false) == NetError::Rejected);
    is("404 -> rejected", classifyFailure(false, false, 404, "", false) == NetError::Rejected);

    check::section("retryModel");
    {
        std::vector<std::string> c = {"a/one:free", "b/two:free"};
        is("first candidate", retryModel(c, "x/other") == "a/one:free");
        is("skips the model that answered", retryModel(c, "a/one:free") == "b/two:free");
        is("skips the router", retryModel({"kilo-auto/free", "b/two:free"}, "") == "b/two:free");
        is("none left -> empty", retryModel({"a/one:free"}, "a/one:free").empty());
        is("no candidates -> empty", retryModel({}, "").empty());
    }

    check::section("cleanAssistantText");
    is("bold removed", cleanAssistantText("un **mot** fort") == "un mot fort");
    is("inline code ticks removed", cleanAssistantText("tape `ls`") == "tape ls");
    is("heading marks removed", cleanAssistantText("## Titre\ntexte") == "Titre\ntexte");
    is("mid-line # kept", cleanAssistantText("C# et F#") == "C# et F#");
    is("accents kept", cleanAssistantText("r\xc3\xa9ponse \xe6\x97\xa5") == "r\xc3\xa9ponse \xe6\x97\xa5");
    is("emoji dropped (no glyph)", cleanAssistantText("ok \xf0\x9f\x8e\xae!") == "ok !");
    is("truncated UTF-8 tail does not overrun", cleanAssistantText("a\xe6\x97").size() <= 3);

    return check::report("kilo");
}
