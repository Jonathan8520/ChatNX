#pragma once
#include <cstddef>
#include <string>

// ============================================================================
//  JSON — two tools for two jobs.
//
//  The find()-based helpers (parseJsonStringAt, jsonStringValue, ...) read
//  config.json, which ChatNX writes itself and keeps flat and tiny.
//
//  API responses go through cJSON (vendored, MIT): a chat completion nests the
//  answer three levels down, can hold null or an array where a string usually
//  is, and the model catalog is ~625 KB of nested objects. A substring search
//  cannot tell those shapes apart; a real parser can.
// ============================================================================

bool parseJsonStringAt(const std::string& json, size_t quote, std::string& out);
std::string jsonStringValue(const std::string& json, const char* key);
// The boolean value of a top-level-style "key": true/false, or `fallback` when
// the key is absent or holds anything else (a string "true" is not a bool).
bool jsonBoolValue(const std::string& json, const char* key, bool fallback);

// OpenAI-shaped chat completion: choices[0].message.content. A string is
// returned as is; an array of parts yields its text parts joined; null, an
// empty string or anything unparsable yields "".
std::string extractChatContent(const std::string& json);

// choices[0].message.tool_calls[0].function: fills `name` and `arguments` (the
// arguments are themselves a JSON document, as a string). False if absent.
bool extractToolCall(const std::string& json, std::string& name, std::string& arguments);

// A string field of a JSON object document, parsed properly (cJSON). Used for
// a tool call's arguments ({"prompt":"..."}). "" when absent or not a string.
std::string jsonObjectString(const std::string& json, const char* key);

// The top-level "model" of a completion: the model that actually answered
// (kilo-auto/free reports the one it routed to).
std::string extractResponseModel(const std::string& json);

// error.message (or a top-level "message") of an error body, for display.
std::string extractApiError(const std::string& json);
// error.code of an error body when it is a string (e.g. PAID_MODEL_AUTH_REQUIRED).
std::string extractApiErrorCode(const std::string& json);
