// Response parsing: the shapes Kilo Gateway actually returns (captured live on
// 2026-12-06), and the shapes that must not be mistaken for an answer.
#include "check.h"
#include "suites.h"
#include "json.h"

using check::is;

// A real kilo-auto/free answer (routed to beam-contributor).
static const char* KILO_ANSWER = R"JSON({"id":"gen_01M94BZ6N3JKHTB0TTXVRS9BE7","object":"chat.completion","created":1796516846,"model":"reflection/beam-contributor","choices":[{"index":0,"message":{"role":"assistant","content":"La capitale du Japon est Tokyo."},"logprobs":null,"finish_reason":"stop"}],"usage":{"prompt_tokens":72,"completion_tokens":73,"total_tokens":145,"cost":0,"is_byok":false,"prompt_tokens_details":{"cached_tokens":0,"audio_tokens":0,"video_tokens":0},"cost_details":{"upstream_inference_cost":0,"upstream_inference_prompt_cost":0,"upstream_inference_completions_cost":0},"completion_tokens_details":{"reasoning_tokens":63,"image_tokens":0},"cache_creation_input_tokens":0},"system_fingerprint":"fp_wfdrgow6p1","generationId":"gen_01M94BZ6N3JKHTB0TTXVRS9BE7"})JSON";

// A real tool-call turn: content is null, the prompt is in the arguments string.
static const char* KILO_TOOL_CALL = R"JSON({"id":"gen_01M94BZCM7B1DNHF5BQT4PV720","object":"chat.completion","created":1796516854,"model":"reflection/beam-contributor","choices":[{"index":0,"message":{"role":"assistant","content":null,"tool_calls":[{"id":"call-43da0707-daf8-4f88-bdab-b40e28cdc33a","type":"function","function":{"name":"generate_image","arguments":"{\"prompt\": \"A duck wearing full medieval knight armor, standing upright in a heroic pose, shiny steel plates with intricate engravings, feathered crest on the helmet, small shield and sword, dramatic lighting, fantasy illustration style, high detail\"}"}}]},"logprobs":null,"finish_reason":"tool_calls"}],"usage":{"prompt_tokens":248,"completion_tokens":134,"total_tokens":382,"cost":0,"is_byok":false,"prompt_tokens_details":{"cached_tokens":192,"audio_tokens":0,"video_tokens":0},"cost_details":{"upstream_inference_cost":0,"upstream_inference_prompt_cost":0,"upstream_inference_completions_cost":0},"completion_tokens_details":{"reasoning_tokens":73,"image_tokens":0},"cache_creation_input_tokens":0},"system_fingerprint":"fp_9lie9mnlt4","generationId":"gen_01M94BZCM7B1DNHF5BQT4PV720"})JSON";

// A real refusal for a paid model without a key (HTTP 401).
static const char* KILO_PAID_401 = R"JSON({"error":{"code":"PAID_MODEL_AUTH_REQUIRED","message":"You need to sign in to use this model."},"error_type":"paid_model_auth_required"})JSON";

int run_json() {
    check::reset();
    check::section("extractChatContent - real responses");
    is("plain answer", extractChatContent(KILO_ANSWER) == "La capitale du Japon est Tokyo.",
       extractChatContent(KILO_ANSWER));
    is("tool-call turn has no content (null)", extractChatContent(KILO_TOOL_CALL).empty());
    is("error body has no content", extractChatContent(KILO_PAID_401).empty());
    is("model that answered", extractResponseModel(KILO_ANSWER) == "reflection/beam-contributor",
       extractResponseModel(KILO_ANSWER));

    check::section("extractChatContent - other shapes");
    is("empty string content",
       extractChatContent(R"({"choices":[{"message":{"role":"assistant","content":""}}]})").empty());
    // Parts arrays: reasoning parts are private scratch work, never the answer.
    is("array of parts, reasoning skipped",
       extractChatContent(R"({"choices":[{"message":{"content":[{"type":"reasoning","text":"hmm"},{"type":"text","text":"PONG"}]}}]})")
           == "PONG");
    is("two text parts joined",
       extractChatContent(R"({"choices":[{"message":{"content":[{"type":"text","text":"a"},{"type":"text","text":"b"}]}}]})")
           == "a\nb");
    is("no choices", extractChatContent(R"({"choices":[]})").empty());
    is("empty document", extractChatContent("{}").empty());
    is("not JSON at all", extractChatContent("<html>502 Bad Gateway</html>").empty());
    is("truncated mid-string",
       extractChatContent(R"({"choices":[{"message":{"content":"unterminated)").empty());
    is("escapes and accents survive",
       extractChatContent(R"({"choices":[{"message":{"content":"a\"b\nc\td 30\u20ac r\u00e9ponse"}}]})")
           == "a\"b\nc\td 30\xe2\x82\xac r\xc3\xa9ponse");
    is("surrogate pair (emoji) decoded",
       extractChatContent(R"({"choices":[{"message":{"content":"\ud83c\udfae"}}]})") == "\xf0\x9f\x8e\xae");

    check::section("extractToolCall");
    {
        std::string name, args;
        bool got = extractToolCall(KILO_TOOL_CALL, name, args);
        is("real tool call found", got && name == "generate_image", name);
        std::string prompt = jsonObjectString(args, "prompt");
        is("prompt read from the arguments string",
           prompt.rfind("A duck wearing full medieval knight armor", 0) == 0, prompt);
    }
    {
        std::string name, args;
        is("plain answer: no tool call", !extractToolCall(KILO_ANSWER, name, args));
        is("arguments sent as an object",
           extractToolCall(R"({"choices":[{"message":{"content":null,"tool_calls":[{"function":{"name":"generate_image","arguments":{"prompt":"a cat"}}}]}}]})", name, args)
           && jsonObjectString(args, "prompt") == "a cat", args);
        is("empty tool_calls array", !extractToolCall(R"({"choices":[{"message":{"tool_calls":[]}}]})", name, args));
        is("arguments that are not JSON -> no prompt", jsonObjectString("{\"prompt\": unterminated", "prompt").empty());
    }

    check::section("errors");
    is("paid model: code", extractApiErrorCode(KILO_PAID_401) == "PAID_MODEL_AUTH_REQUIRED");
    is("paid model: message", extractApiError(KILO_PAID_401) == "You need to sign in to use this model.",
       extractApiError(KILO_PAID_401));
    is("text-only rejection message",
       extractApiError(R"({"error":{"message":"This model supports text input only.","code":400}})")
           == "This model supports text input only.");
    is("numeric code is not a string code",
       extractApiErrorCode(R"({"error":{"message":"x","code":400}})").empty());
    is("plain-string error", extractApiError(R"({"error":"Model not found: x"})") == "Model not found: x");
    is("top-level message", extractApiError(R"({"message":"Model not found: x","code":"bad_request"})")
           == "Model not found: x");
    is("no error present", extractApiError(R"({"choices":[]})").empty());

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

    return check::report("json");
}
