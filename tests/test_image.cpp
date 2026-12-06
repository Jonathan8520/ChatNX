// The image path, end to end and offline: what the app does with the bytes the
// image service returns (name the file from its magic bytes, save it, decode
// it), the request URL, the cooldown arithmetic, and the data-URL a screenshot
// travels in. run.sh passes the asset paths as arguments.
#include "check.h"
#include "suites.h"
#include "imagegen.h"
#include "store.h"
#include "util.h"
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

using check::is;

// Deliberately the app's own readFile() rather than an ifstream: it is the
// function that actually loads images on the console, so it gets covered too.
static std::string slurp(const char* path) { return readFile(path); }

// The inverse of the data-URL kilo.cpp builds for a screenshot.
static std::string decodeDataUrl(const std::string& result) {
    size_t mark = result.find("base64,");
    if (mark == std::string::npos) return {};
    return base64Decode(result.substr(mark + 7));
}

static void decodes(const char* label, const std::string& bytes) {
    int w = 0, h = 0, ch = 0;
    unsigned char* px = stbi_load_from_memory((const unsigned char*)bytes.data(), (int)bytes.size(),
                                              &w, &h, &ch, 4);
    const char* why = stbi_failure_reason();
    is((std::string(label) + ": stb_image decodes").c_str(), px != nullptr,
       px ? (std::to_string(w) + "x" + std::to_string(h)) : std::string(why ? why : "unknown"), true);
    if (px) {
        is((std::string(label) + ": non-zero dimensions").c_str(), w > 0 && h > 0,
           std::to_string(w) + "x" + std::to_string(h));
        stbi_image_free(px);
    }
}

int run_image(const char* pngPath, const char* jpgPath) {
    check::reset();
    const std::string png = slurp(pngPath);
    const std::string jpg = slurp(jpgPath);
    is("assets readable", !png.empty() && !jpg.empty(),
       std::to_string(png.size()) + " / " + std::to_string(jpg.size()) + " bytes");
    if (png.empty() || jpg.empty()) return check::report("image");

    check::section("generated image: the bytes name the file");
    {
        is("JPEG bytes -> .jpg", extensionForImageBytes(jpg) == ".jpg");
        is("PNG bytes -> .png", extensionForImageBytes(png) == ".png");
        is("neither -> refused", extensionForImageBytes("GIF89a....").empty() && extensionForImageBytes("").empty()
           && extensionForImageBytes("\xFF\xD8").empty());
        // A 402 JSON body must never pass for a picture.
        is("rate-limit JSON is not an image",
           extensionForImageBytes(R"({"status":402,"success":false,"error":{"code":"FREE_LIMIT"}})").empty());
        std::vector<unsigned char> jb(jpg.begin(), jpg.end()), pb(png.begin(), png.end());
        std::string jpath = saveGeneratedImage(jb), ppath = saveGeneratedImage(pb);
        is("a JPEG is saved as .jpg", jpath.size() > 4 && jpath.compare(jpath.size() - 4, 4, ".jpg") == 0, jpath);
        is("a PNG is saved as .png", ppath.size() > 4 && ppath.compare(ppath.size() - 4, 4, ".png") == 0, ppath);
        is("saved bytes intact", readFile(jpath.c_str()) == jpg && readFile(ppath.c_str()) == png);
        std::string junk = "not an image at all, but long enough";
        is("unknown bytes are not saved", saveGeneratedImage(std::vector<unsigned char>(junk.begin(), junk.end())).empty());
        remove(jpath.c_str());
        remove(ppath.c_str());
    }

    check::section("Pollinations request URL");
    {
        std::string u = pollinationsUrl("un canard en armure, style 16-bit", 42);
        is("documented shape", u == "https://image.pollinations.ai/prompt/un%20canard%20en%20armure%2C%20style%2016-bit"
                                    "?width=768&height=768&seed=42", u);
        is("slashes and query characters escaped", pollinationsUrl("a/b?c=d&e#f", 1).find("a%2Fb%3Fc%3Dd%26e%23f?") != std::string::npos);
        is("UTF-8 escaped byte by byte", pollinationsUrl("\xc3\xa9", 1).find("/prompt/%C3%A9?") != std::string::npos);
        std::string longPrompt(800, 'a');
        longPrompt += "\xe6\x97\xa5";
        std::string lu = pollinationsUrl(longPrompt, 7);
        size_t start = lu.find("/prompt/") + 8, end = lu.find('?');
        is("prompt capped at 500 bytes", end - start == 500, std::to_string(end - start));
        std::string jp;
        for (int i = 0; i < 200; ++i) jp += "\xe6\x97\xa5";   // 600 bytes of 3-byte characters
        std::string ju = pollinationsUrl(jp, 7);
        size_t js = ju.find("/prompt/") + 8, je = ju.find('?');
        is("cap never splits a character", (je - js) % 9 == 0 && (je - js) / 3 <= 500, std::to_string(je - js));
    }

    check::section("cooldown arithmetic");
    is("ready -> 0", secondsUntil(10000, 10000) == 0 && secondsUntil(20000, 10000) == 0);
    is("rounds up", secondsUntil(10000, 10001) == 1 && secondsUntil(10000, 55000) == 45);
    is("survives the tick wrap", secondsUntil(0xFFFFF000u, 0x00001000u) == 9
       && secondsUntil(0x00001000u, 0xFFFFF000u) == 0);

    check::section("screenshot data-URL round-trip");
    {
        std::string dataUrl = "data:image/png;base64," + base64Encode(png);
        std::string decoded = decodeDataUrl(dataUrl);
        is("bytes survive the data-URL round-trip", decoded == png,
           std::to_string(decoded.size()) + " vs " + std::to_string(png.size()));
        is("PNG signature intact",
           decoded.size() > 8 && (unsigned char)decoded[0] == 0x89 && decoded.compare(1, 3, "PNG") == 0);
    }

    check::section("decoding the formats the app meets");
    decodes("PNG asset", png);
    decodes("JPEG asset", jpg);

    check::section("hostile input must never crash");
    {
        int w, h, c;
        is("empty buffer rejected",
           stbi_load_from_memory((const unsigned char*)"", 0, &w, &h, &c, 4) == nullptr);
        const char* junk = "this is definitely not an image";
        is("random bytes rejected",
           stbi_load_from_memory((const unsigned char*)junk, (int)strlen(junk), &w, &h, &c, 4) == nullptr);
        std::string truncated = png.substr(0, 64);
        is("truncated PNG rejected cleanly",
           stbi_load_from_memory((const unsigned char*)truncated.data(), (int)truncated.size(),
                                 &w, &h, &c, 4) == nullptr);
        is("invalid base64 payload does not crash", decodeDataUrl("data:image/png;base64,!!!!").size() < 64);
    }

    return check::report("image");
}
