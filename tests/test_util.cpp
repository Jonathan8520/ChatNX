// Encoding and escaping. Everything here sits on a path where a silent bug
// corrupts user data: chat requests, saved history, image and audio payloads.
#include "check.h"
#include "suites.h"
#include "util.h"
#include "json.h"

using check::is;
using check::bytes;

// jsonEscape's real contract is not "reversible" but "always produces a JSON
// string the parser can read back". Checked with the app's own parser.
static bool jsonRoundTrip(const std::string& raw) {
    std::string doc = "{\"k\":\"" + jsonEscape(raw) + "\"}";
    return jsonStringValue(doc, "k") == raw;
}

int run_util() {
    check::reset();
    check::section("base64 - carries images and STT audio");
    is("plain text", base64Decode(base64Encode("hello")) == "hello");
    // The classic trap: bytes >= 0x80 read as signed char and corrupted.
    std::string high = bytes({0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF, 0x89, 0x50, 0x4E, 0x47});
    is("binary bytes 0x00..0xFF", base64Decode(base64Encode(high)) == high);
    bool padding = true;
    for (int n = 0; n <= 24; ++n) {
        std::string s((size_t)n, '\xB7');
        if (base64Decode(base64Encode(s)) != s) padding = false;
    }
    is("every length 0..24 (padding)", padding);
    is("empty input", base64Encode("").empty() && base64Decode("").empty());
    is("invalid base64 does not crash", base64Decode("!!!!not base64@@@@").size() < 64);

    check::section("jsonEscape - every request depends on it");
    is("quotes and backslashes", jsonRoundTrip("he said \"hi\" \\ end"));
    is("newline and tab", jsonRoundTrip("line1\nline2\tend"));
    is("carriage return", jsonRoundTrip("a\rb"));
    is("UTF-8 accents", jsonRoundTrip("\xc3\xa9t\xc3\xa9, o\xc3\xb9, na\xc3\xafve, 30\xe2\x82\xac"));
    is("UTF-8 CJK", jsonRoundTrip("\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e"));
    is("emoji (4-byte)", jsonRoundTrip("\xf0\x9f\x8e\xae ok"));
    is("empty string", jsonRoundTrip(""));
    // Control characters are DROPPED, never emitted raw: that keeps the output
    // valid JSON, which matters more than preserving a stray 0x01.
    {
        std::string doc = "{\"k\":\"" + jsonEscape(bytes({'a', 0x01, 0x02, 0x1F, 'b'})) + "\"}";
        is("control chars < 0x20 are stripped", jsonStringValue(doc, "k") == "ab");
    }
    {
        bool allParse = true;
        for (int b = 0; b <= 255; ++b) {
            std::string doc = "{\"k\":\"" + jsonEscape(bytes({'x', b, 'y'})) + "\"}";
            std::string back;
            if (!parseJsonStringAt(doc, doc.find(':') + 1, back)) allParse = false;
            else if (back.front() != 'x' || back.back() != 'y') allParse = false;
        }
        is("fuzz all 256 byte values: output stays parseable", allParse);
    }

    check::section(".cnx escaping - data loss if broken");
    auto cnx = [](const std::string& raw) { return storageUnescape(storageEscape(raw)) == raw; };
    is("text containing TABs", cnx("column1\tcolumn2"));
    is("multi-line text", cnx("line1\nline2\nline3"));
    is("literal backslashes", cnx("path\\to\\file"));
    is("tab + newline + backslash mixed", cnx("a\tb\nc\\d\\ne"));
    {
        auto f = splitTabs("a\tb\t\td");
        is("splitTabs keeps empty fields", f.size() == 4 && f[0] == "a" && f[2].empty() && f[3] == "d");
        // A message whose own text holds tabs must not invent extra columns.
        auto g = splitTabs("user\t" + storageEscape("text\twith\ttabs") + "\t2026-01-01");
        is("escaped text does not split columns",
           g.size() == 3 && storageUnescape(g[1]) == "text\twith\ttabs");
        bool allCnx = true;
        for (int b = 0; b <= 255; ++b) {
            std::string raw = bytes({'a', b, 'b', '\t', 'c', '\n', 'd'});
            if (storageUnescape(storageEscape(raw)) != raw) allCnx = false;
        }
        is("fuzz all 256 byte values: exact round-trip", allCnx);
    }

    check::section("utf8Truncate - must never split a character");
    {
        std::string jp = "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e";   // 3 chars x 3 bytes
        bool clean = true;
        for (size_t n = 0; n <= jp.size() + 2; ++n) {
            std::string t = utf8Truncate(jp, n);
            if (t.size() % 3 != 0 || jp.compare(0, t.size(), t) != 0) clean = false;
        }
        is("CJK cut at every length", clean);
        std::string em = "ab\xf0\x9f\x8e\xae cd";
        bool bounded = true;
        for (size_t n = 0; n <= em.size(); ++n) if (utf8Truncate(em, n).size() > n) bounded = false;
        is("emoji: never exceeds the limit", bounded);
    }

    check::section("titleFromText - conversation titles");
    is("short text kept", titleFromText("Hello there") == "Hello there");
    is("cut at a word boundary",
       titleFromText("Which Zelda game should a beginner start with on Switch?") == "Which Zelda game should a beginner start");
    is("newlines flattened", titleFromText("one\ntwo") == "one two");
    is("leading spaces and trailing punctuation dropped", titleFromText("  hi, ") == "hi");
    {
        std::string jp;
        for (int i = 0; i < 20; ++i) jp += "\xe6\x97\xa5";   // 60 bytes, no spaces
        std::string t = titleFromText(jp);
        is("no space: hard cut on a character boundary", t.size() == 39 && t.size() % 3 == 0);
    }
    is("CJK: cut after the question mark",
       titleFromText("\xe6\x97\xa5\xe6\x9c\xac\xe3\x81\xae\xe9\xa6\x96\xe9\x83\xbd\xe3\x81\xaf\xe3\x81\xa9\xe3\x81\x93\xe3\x81\xa7\xe3\x81\x99\xe3\x81\x8b\xef\xbc\x9f"
                     "\xe4\xb8\x80\xe6\x96\x87\xe3\x81\xa7\xe7\xad\x94\xe3\x81\x88\xe3\x81\xa6") ==
       "\xe6\x97\xa5\xe6\x9c\xac\xe3\x81\xae\xe9\xa6\x96\xe9\x83\xbd\xe3\x81\xaf\xe3\x81\xa9\xe3\x81\x93\xe3\x81\xa7\xe3\x81\x99\xe3\x81\x8b\xef\xbc\x9f");
    is("empty", titleFromText("").empty());

    check::section("percentEncode - the image prompt rides in a URL");
    is("unreserved kept", percentEncode("AZaz09-._~") == "AZaz09-._~");
    is("space and reserved escaped", percentEncode(" /?#&=+%") == "%20%2F%3F%23%26%3D%2B%25");
    is("bytes >= 0x80 escaped, uppercase hex", percentEncode("\xc3\xa9\xff") == "%C3%A9%FF");
    is("control chars escaped", percentEncode(std::string("a\nb\0c", 5)) == "a%0Ab%00c");
    is("empty", percentEncode("").empty());

    check::section("system language (stub reports failure)");
    is("falls back to \"en\"", detectSystemLanguage() == "en");

    return check::report("util");
}
