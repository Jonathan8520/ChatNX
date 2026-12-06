#include "util.h"
#include "constants.h"

#include <switch.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <sys/stat.h>

std::string nowText() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char out[32];
    std::strftime(out, sizeof(out), "%Y-%m-%d %H:%M", &tm);
    return out;
}

std::string newId() {
    static unsigned counter = 0;
    return std::to_string((unsigned long long)std::time(nullptr)) + "-" + std::to_string(++counter);
}

std::string storageEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

std::string storageUnescape(const std::string& value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 >= value.size()) { out += value[i]; continue; }
        char c = value[++i];
        if (c == 'n') out += '\n';
        else if (c == 'r') out += '\r';
        else if (c == 't') out += '\t';
        else out += c;
    }
    return out;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t end = line.find('\t', start);
        out.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

std::string jsonEscape(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 16);
    for (unsigned char c : value) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) out += (char)c;
                break;
        }
    }
    return out;
}

std::string base64Encode(const std::string& data) {
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        unsigned value = (unsigned char)data[i] << 16;
        if (i + 1 < data.size()) value |= (unsigned char)data[i + 1] << 8;
        if (i + 2 < data.size()) value |= (unsigned char)data[i + 2];
        out += chars[(value >> 18) & 63]; out += chars[(value >> 12) & 63];
        out += i + 1 < data.size() ? chars[(value >> 6) & 63] : '=';
        out += i + 2 < data.size() ? chars[value & 63] : '=';
    }
    return out;
}

std::string base64Decode(const std::string& b64) {
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int rev[256];
    for (int i = 0; i < 256; ++i) rev[i] = -1;
    for (int i = 0; i < 64; ++i) rev[(unsigned char)chars[i]] = i;
    std::string out;
    out.reserve(b64.size() / 4 * 3);
    int value = 0, bits = 0;
    for (unsigned char c : b64) {
        if (c == '=') break;
        int d = rev[c];
        if (d < 0) continue;                 // skip newlines/whitespace/invalid
        value = (value << 6) | d;
        bits += 6;
        if (bits >= 8) { bits -= 8; out += (char)((value >> bits) & 0xFF); }
    }
    return out;
}

// Truncate to at most maxBytes without splitting a multi-byte UTF-8 character
// (a split leaves a dangling continuation byte that renders as a broken glyph).
std::string utf8Truncate(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t end = maxBytes;
    // Continuation bytes are 10xxxxxx; back up until `end` sits on a char boundary.
    while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) --end;
    return s.substr(0, end);
}

// A conversation title from the first message: one line, at most 40 bytes,
// cut after the last word or sentence when one ends past the first third (so
// a word is not chopped in half), trailing punctuation dropped.
std::string titleFromText(const std::string& text) {
    std::string line = text;
    for (char& c : line) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    size_t b = line.find_first_not_of(' ');
    line = b == std::string::npos ? std::string() : line.substr(b);
    const size_t maxBytes = 40;
    if (line.size() > maxBytes) {
        std::string cut = utf8Truncate(line, maxBytes);
        if (line[cut.size()] != ' ') {
            size_t best = cut.find_last_of(' ');   // cut before the space...
            if (best == std::string::npos) best = 0;
            // ...or after CJK punctuation, which ends a phrase without a space.
            for (const char* p : {"\xe3\x80\x82", "\xe3\x80\x81", "\xef\xbc\x9f", "\xef\xbc\x81", "\xef\xbc\x8c"}) {
                size_t at = cut.rfind(p);
                if (at != std::string::npos) best = std::max(best, at + 3);
            }
            if (best >= maxBytes / 3) cut.resize(best);
        }
        line = cut;
    }
    while (!line.empty() && std::strchr(" ,;:-", line.back())) line.pop_back();
    return line;
}

bool imageExtension(const std::string& path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png";
}

std::string readFile(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string out;
    if (size > 0) {
        out.resize((size_t)size);
        fread(&out[0], 1, out.size(), f);
    }
    fclose(f);
    return out;
}

std::string readLineFromFile(FILE* f) {
    std::string line;
    int c;
    while ((c = fgetc(f)) != EOF) {
        if (c == '\n') break;
        if (c != '\r') line += (char)c;
    }
    return line;
}

std::string detectSystemLanguage() {
    if (R_FAILED(setInitialize())) return "en";
    u64 code = 0;
    SetLanguage lang = SetLanguage_ENUS;
    bool ok = R_SUCCEEDED(setGetSystemLanguage(&code))
           && R_SUCCEEDED(setMakeLanguage(code, &lang));
    setExit();                      // released on every path, success or not
    if (!ok) return "en";

    // Regional variants collapse onto the language the app actually ships.
    switch (lang) {
        case SetLanguage_JA:     return "ja";
        case SetLanguage_ENUS:   return "en";
        case SetLanguage_FR:     return "fr";
        case SetLanguage_DE:     return "de";
        case SetLanguage_IT:     return "it";
        case SetLanguage_ES:     return "es";
        case SetLanguage_ZHCN:   return "zh-CN";
        case SetLanguage_KO:     return "ko";
        case SetLanguage_NL:     return "nl";
        case SetLanguage_PT:     return "pt";
        case SetLanguage_RU:     return "ru";
        case SetLanguage_ZHTW:   return "zh-TW";
        case SetLanguage_ENGB:   return "en";      // British English
        case SetLanguage_FRCA:   return "fr";      // Canadian French
        case SetLanguage_ES419:  return "es";      // Latin American Spanish
        case SetLanguage_ZHHANS: return "zh-CN";   // [4.0.0+]
        case SetLanguage_ZHHANT: return "zh-TW";   // [4.0.0+]
        case SetLanguage_PTBR:   return "pt";      // [10.1.0+]
        // A future firmware language this build predates: English, not the
        // developer's own locale.
        default:                 return "en";
    }
}

bool copyFile(const std::string& src, const std::string& dst) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    mkdir((std::string(CONFIG_DIR) + "/images").c_str(), 0777);

    FILE* fsrc = fopen(src.c_str(), "rb");
    if (!fsrc) return false;
    FILE* fdst = fopen(dst.c_str(), "wb");
    if (!fdst) {
        fclose(fsrc);
        return false;
    }
    char buf[8192];
    size_t bytes;
    while ((bytes = fread(buf, 1, sizeof(buf), fsrc)) > 0) {
        if (fwrite(buf, 1, bytes, fdst) != bytes) {
            fclose(fsrc);
            fclose(fdst);
            return false;
        }
    }
    fclose(fsrc);
    fclose(fdst);
    return true;
}

std::string percentEncode(const std::string& s) {
    static const char HEX[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                || c == '-' || c == '.' || c == '_' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += HEX[c >> 4];
            out += HEX[c & 15];
        }
    }
    return out;
}
