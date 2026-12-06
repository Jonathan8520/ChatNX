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
