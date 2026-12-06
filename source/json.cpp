#include "json.h"

#include <cstdlib>
#include <cstring>

bool parseJsonStringAt(const std::string& json, size_t quote, std::string& out) {
    if (quote >= json.size() || json[quote] != '"') return false;
    out.clear();
    for (size_t i = quote + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"') return true;
        if (c != '\\') { out += c; continue; }
        if (++i >= json.size()) return false;
        c = json[i];
        switch (c) {
            case '"':  out += '"';  break;
            case '\\': out += '\\'; break;
            case '/':  out += '/';  break;
            case 'b':  out += '\b'; break;
            case 'f':  out += '\f'; break;
            case 'n':  out += '\n'; break;
            case 'r':  out += '\r'; break;
            case 't':  out += '\t'; break;
            case 'u': {
                if (i + 4 >= json.size()) return false;
                unsigned int cp = 0;
                for (int j = 0; j < 4; ++j) {
                    char h = json[++i];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                    else return false;
                }
                if (cp <= 0x7F) out += (char)cp;
                else if (cp <= 0x7FF) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
                break;
            }
            default: return false;
        }
    }
    return false;
}

static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

// Can a key legitimately start at `pos`? In JSON only right after '{' or ',',
// or at the very start of a fragment. Checking this rejects two matches that a
// plain find() would happily accept: a key quoted inside someone else's value,
// and a key on a "// commented out" line (JSON has no comments, but people
// hand-editing config.json write them anyway — and the comment would win).
static bool isKeyPosition(const std::string& json, size_t pos) {
    while (pos > 0) {
        char c = json[--pos];
        if (isSpace(c)) continue;
        return c == '{' || c == ',';
    }
    return true;   // start of the document
}

std::string jsonStringValue(const std::string& json, const char* key) {
    std::string marker = std::string("\"") + key + "\"";
    for (size_t pos = json.find(marker); pos != std::string::npos;
         pos = json.find(marker, pos + 1)) {
        if (!isKeyPosition(json, pos)) continue;   // not a key here — keep looking
        size_t colon = json.find(':', pos + marker.size());
        if (colon == std::string::npos) return {};
        // The value must be a string starting right here. Without this check a
        // non-string value ("model": 42, or null) would send find('"') on to the
        // NEXT key and return its name as the value.
        size_t v = colon + 1;
        while (v < json.size() && isSpace(json[v])) ++v;
        if (v >= json.size() || json[v] != '"') return {};
        std::string value;
        parseJsonStringAt(json, v, value);
        return value;
    }
    return {};
}

bool jsonBoolValue(const std::string& json, const char* key, bool fallback) {
    std::string marker = std::string("\"") + key + "\"";
    for (size_t pos = json.find(marker); pos != std::string::npos;
         pos = json.find(marker, pos + 1)) {
        if (!isKeyPosition(json, pos)) continue;
        size_t colon = json.find(':', pos + marker.size());
        if (colon == std::string::npos) return fallback;
        size_t v = colon + 1;
        while (v < json.size() && isSpace(json[v])) ++v;
        if (json.compare(v, 4, "true") == 0)  return true;
        if (json.compare(v, 5, "false") == 0) return false;
        return fallback;
    }
    return fallback;
}

double jsonNumberAfter(const std::string& json, const char* key, size_t start) {
    size_t pos = json.find(std::string("\"") + key + "\"", start);
    if (pos == std::string::npos || (pos = json.find(':', pos)) == std::string::npos) return 0;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

// Pulls the assistant's reply out of a /drivers/call chat response. It always
// lives at result.message.content, but the shape depends on which provider the
// `ai-chat` driver routed to:
//   OpenAI / Gemini / DeepSeek — content is a plain string.
//   Anthropic — content is an ARRAY of typed blocks, and reasoning models emit a
//     "thinking" block BEFORE the answer, so taking the first block blindly would
//     show the model's private reasoning instead of its reply. We take the first
//     block whose type is "text".
// Anything else (notably content:null, which is what a tool-call turn returns)
// yields an empty string, which the caller treats as a bad response.
std::string extractAssistantText(const std::string& json) {
    size_t result = json.find("\"result\"");
    if (result == std::string::npos) return {};
    size_t message = json.find("\"message\"", result);
    if (message == std::string::npos) return {};
    size_t content = json.find("\"content\"", message);
    if (content == std::string::npos) return {};
    size_t colon = json.find(':', content + 9);
    if (colon == std::string::npos) return {};
    size_t v = colon + 1;
    while (v < json.size() && isSpace(json[v])) ++v;
    if (v >= json.size()) return {};

    std::string out;
    if (json[v] == '"') {                       // string content — done
        if (!parseJsonStringAt(json, v, out)) return {};
        return out;
    }
    if (json[v] != '[') return {};              // null, or a shape we don't know

    static const char* MARK = "\"type\":\"text\"";
    size_t end   = json.find(']', v);
    size_t block = json.find(MARK, v);
    if (block == std::string::npos) return {};
    if (end != std::string::npos && block > end) return {};   // marker is past the array
    size_t text = json.find("\"text\"", block + std::strlen(MARK));
    if (text == std::string::npos) return {};
    size_t tcolon = json.find(':', text + 6);
    if (tcolon == std::string::npos) return {};
    size_t q = tcolon + 1;
    while (q < json.size() && isSpace(json[q])) ++q;
    if (q >= json.size() || json[q] != '"') return {};
    if (!parseJsonStringAt(json, q, out)) return {};
    return out;
}

std::string extractApiError(const std::string& json) {
    size_t error = json.find("\"error\"");
    size_t message = json.find("\"message\"", error == std::string::npos ? 0 : error);
    if (message == std::string::npos) return {};
    size_t colon = json.find(':', message + 9);
    if (colon == std::string::npos) return {};   // no ':' after "message": bail
    size_t quote = json.find('"', colon + 1);
    std::string out;
    parseJsonStringAt(json, quote, out);
    return out;
}
