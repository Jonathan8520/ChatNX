#pragma once
#include <cstddef>
#include <string>

// ============================================================================
//  JSON — lightweight extraction (no external dependency, enough for the API).
// ============================================================================

bool parseJsonStringAt(const std::string& json, size_t quote, std::string& out);
std::string jsonStringValue(const std::string& json, const char* key);
// The boolean value of a top-level-style "key": true/false, or `fallback` when
// the key is absent or holds anything else (a string "true" is not a bool).
bool jsonBoolValue(const std::string& json, const char* key, bool fallback);
double jsonNumberAfter(const std::string& json, const char* key, size_t start = 0);

std::string extractAssistantText(const std::string& json);
std::string extractApiError(const std::string& json);
