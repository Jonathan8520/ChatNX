#include "json.h"
#include "cJSON.h"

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

namespace {

// Owns a parsed document for the duration of one helper call.
struct Doc {
    cJSON* root;
    explicit Doc(const std::string& json) : root(cJSON_ParseWithLength(json.data(), json.size())) {}
    ~Doc() { cJSON_Delete(root); }
    Doc(const Doc&) = delete;
    Doc& operator=(const Doc&) = delete;
};

// choices[0].message, or null.
const cJSON* firstMessage(const cJSON* root) {
    const cJSON* choices = cJSON_GetObjectItemCaseSensitive(root, "choices");
    const cJSON* first = cJSON_IsArray(choices) ? cJSON_GetArrayItem(choices, 0) : nullptr;
    return first ? cJSON_GetObjectItemCaseSensitive(first, "message") : nullptr;
}

std::string stringOf(const cJSON* item) {
    return (cJSON_IsString(item) && item->valuestring) ? std::string(item->valuestring) : std::string();
}

}  // namespace

std::string extractChatContent(const std::string& json) {
    Doc doc(json);
    const cJSON* content = cJSON_GetObjectItemCaseSensitive(firstMessage(doc.root), "content");
    if (cJSON_IsString(content)) return stringOf(content);
    // Some providers send the content as an array of typed parts. Keep the text
    // parts only: a reasoning part is the model's private scratchpad, not the
    // answer, and must never be shown as if it were.
    std::string out;
    if (cJSON_IsArray(content)) {
        const cJSON* part = nullptr;
        cJSON_ArrayForEach(part, content) {
            if (stringOf(cJSON_GetObjectItemCaseSensitive(part, "type")) != "text") continue;
            std::string text = stringOf(cJSON_GetObjectItemCaseSensitive(part, "text"));
            if (text.empty()) continue;
            if (!out.empty()) out += "\n";
            out += text;
        }
    }
    return out;
}

bool extractToolCall(const std::string& json, std::string& name, std::string& arguments) {
    Doc doc(json);
    const cJSON* calls = cJSON_GetObjectItemCaseSensitive(firstMessage(doc.root), "tool_calls");
    const cJSON* first = cJSON_IsArray(calls) ? cJSON_GetArrayItem(calls, 0) : nullptr;
    const cJSON* fn = first ? cJSON_GetObjectItemCaseSensitive(first, "function") : nullptr;
    if (!fn) return false;
    name = stringOf(cJSON_GetObjectItemCaseSensitive(fn, "name"));
    const cJSON* args = cJSON_GetObjectItemCaseSensitive(fn, "arguments");
    if (cJSON_IsString(args)) {
        arguments = stringOf(args);
    } else if (cJSON_IsObject(args)) {        // a few providers send the object itself
        char* printed = cJSON_PrintUnformatted(args);
        arguments = printed ? printed : "";
        cJSON_free(printed);
    } else {
        arguments.clear();
    }
    return !name.empty();
}

std::string jsonObjectString(const std::string& json, const char* key) {
    Doc doc(json);
    return stringOf(cJSON_GetObjectItemCaseSensitive(doc.root, key));
}

std::string extractResponseModel(const std::string& json) {
    Doc doc(json);
    return stringOf(cJSON_GetObjectItemCaseSensitive(doc.root, "model"));
}

std::string extractApiError(const std::string& json) {
    Doc doc(json);
    if (!doc.root) return {};
    const cJSON* error = cJSON_GetObjectItemCaseSensitive(doc.root, "error");
    if (cJSON_IsObject(error)) {
        std::string msg = stringOf(cJSON_GetObjectItemCaseSensitive(error, "message"));
        if (!msg.empty()) return msg;
    }
    std::string msg = stringOf(cJSON_GetObjectItemCaseSensitive(doc.root, "message"));
    if (!msg.empty()) return msg;
    return stringOf(error);                   // {"error":"plain text"}
}

std::string extractApiErrorCode(const std::string& json) {
    Doc doc(json);
    const cJSON* error = cJSON_GetObjectItemCaseSensitive(doc.root, "error");
    return stringOf(cJSON_GetObjectItemCaseSensitive(error, "code"));
}
