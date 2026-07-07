#include "json.h"

#include <cstdlib>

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

std::string jsonStringValue(const std::string& json, const char* key) {
    std::string marker = std::string("\"") + key + "\"";
    size_t pos = json.find(marker);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + marker.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    std::string value;
    parseJsonStringAt(json, pos, value);
    return value;
}

double jsonNumberAfter(const std::string& json, const char* key, size_t start) {
    size_t pos = json.find(std::string("\"") + key + "\"", start);
    if (pos == std::string::npos || (pos = json.find(':', pos)) == std::string::npos) return 0;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

std::string extractAssistantText(const std::string& json) {
    size_t choices = json.find("\"choices\"");
    if (choices == std::string::npos) return {};
    size_t message = json.find("\"message\"", choices);
    if (message == std::string::npos) return {};
    size_t content = json.find("\"content\"", message);
    if (content == std::string::npos) return {};
    size_t colon = json.find(':', content + 9);
    if (colon == std::string::npos) return {};
    size_t quote = json.find('"', colon + 1);
    std::string out;
    if (!parseJsonStringAt(json, quote, out)) return {};
    return out;
}

std::string extractApiError(const std::string& json) {
    size_t error = json.find("\"error\"");
    size_t message = json.find("\"message\"", error == std::string::npos ? 0 : error);
    if (message == std::string::npos) return {};
    size_t colon = json.find(':', message + 9);
    size_t quote = json.find('"', colon + 1);
    std::string out;
    parseJsonStringAt(json, quote, out);
    return out;
}
