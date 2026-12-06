// Response parsing: the shapes Puter actually returns, and the shapes that must
// not be mistaken for an answer.
#include "check.h"
#include "suites.h"
#include "json.h"

using check::is;

int run_json() {
    check::reset();
    check::section("extractAssistantText - provider shapes");
    // OpenAI / Gemini / DeepSeek: content is a plain string.
    is("string content",
       extractAssistantText(R"({"success":true,"result":{"finish_reason":"stop","message":{"content":"PONG","role":"assistant"}}})") == "PONG");
    // Anthropic: content is an array of typed blocks.
    is("anthropic blocks, text only",
       extractAssistantText(R"({"success":true,"result":{"message":{"content":[{"type":"text","text":"PONG"}]}}})") == "PONG");
    // Reasoning models put a thinking block FIRST. Taking the first block blindly
    // would surface the model's private reasoning instead of its reply.
    is("anthropic blocks, thinking first",
       extractAssistantText(R"({"success":true,"result":{"message":{"content":[{"type":"thinking","thinking":"weighing it up","signature":"abc"},{"type":"text","text":"PONG"}]}}})") == "PONG");
    is("several text blocks -> the first",
       extractAssistantText(R"({"success":true,"result":{"message":{"content":[{"type":"text","text":"first"},{"type":"text","text":"second"}]}}})") == "first");

    check::section("extractAssistantText - must yield nothing");
    // A tool-call turn carries content:null; treating that as an answer would
    // print an empty assistant bubble instead of raising a bad response.
    is("content null (tool call)",
       extractAssistantText(R"({"success":true,"result":{"message":{"content":null,"tool_calls":[{"function":{"name":"x"}}]}}})").empty());
    is("error body", extractAssistantText(R"({"error":"nope","message":"nope"})").empty());
    is("empty document", extractAssistantText("{}").empty());
    is("truncated mid-string", extractAssistantText(R"({"result":{"message":{"content":"unterminated)").empty());
    is("no result key", extractAssistantText(R"({"message":{"content":"orphan"}})").empty());

    check::section("extractAssistantText - content survives intact");
    is("escapes and accents",
       extractAssistantText(R"({"success":true,"result":{"message":{"content":"a\"b\nc\td 30€ réponse"}}})")
           == "a\"b\nc\td 30\xe2\x82\xac r\xc3\xa9ponse");

    check::section("jsonStringValue");
    is("plain lookup", jsonStringValue(R"({"model":"gpt-5.4-nano"})", "model") == "gpt-5.4-nano");
    is("skips a key appearing inside a value",
       jsonStringValue(R"({"note":"the \"model\" field","model":"real"})", "model") == "real");
    is("non-string value is not harvested", jsonStringValue(R"({"model":42,"other":"x"})", "model").empty());
    is("null value is not harvested", jsonStringValue(R"({"model":null,"other":"x"})", "model").empty());
    is("missing key", jsonStringValue(R"({"a":"b"})", "model").empty());

    check::section("jsonBoolValue");
    is("true", jsonBoolValue(R"({"notice_accepted":true})", "notice_accepted", false));
    is("false", !jsonBoolValue(R"({"notice_accepted":false})", "notice_accepted", true));
    is("absent -> fallback", jsonBoolValue(R"({"a":1})", "notice_accepted", true));
    is("string is not a bool", !jsonBoolValue(R"({"notice_accepted":"true"})", "notice_accepted", false));
    is("key inside a value ignored",
       !jsonBoolValue(R"({"x":"\"notice_accepted\":true","notice_accepted":false})", "notice_accepted", true));

    check::section("extractApiError");
    is("puter error body",
       extractApiError(R"({"error":"Model not found: x","message":"Model not found: x","code":"bad_request"})")
           == "Model not found: x");
    is("no error present", extractApiError(R"({"success":true})").empty());

    return check::report("json");
}
