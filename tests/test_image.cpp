// The image path, end to end and offline: a data-URL exactly like the one Puter
// returns is rebuilt from a local asset, then run through the same steps
// generateImage() uses -- locate "base64,", base64Decode, hand the bytes to
// stb_image. run.sh passes the asset paths as arguments.
#include "check.h"
#include "suites.h"
#include "util.h"
#include <cstring>
#include <string>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

using check::is;

// Deliberately the app's own readFile() rather than an ifstream: it is the
// function that actually loads images on the console, so it gets covered too.
static std::string slurp(const char* path) { return readFile(path); }

// Mirrors net.cpp generateImage(): the driver hands back either an inline
// base64 data-URL or a link, and only the data-URL branch is testable offline.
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

    check::section("data-URL round-trip (the shape Puter returns)");
    {
        std::string dataUrl = "data:image/png;base64," + base64Encode(png);
        std::string decoded = decodeDataUrl(dataUrl);
        is("bytes survive the data-URL round-trip", decoded == png,
           std::to_string(decoded.size()) + " vs " + std::to_string(png.size()));
        is("PNG signature intact",
           decoded.size() > 8 && (unsigned char)decoded[0] == 0x89 && decoded.compare(1, 3, "PNG") == 0);
        // generateImage rejects anything under 8 bytes before touching stb_image.
        is("passes the >= 8 byte guard", decoded.size() >= 8);
    }
    {
        // Some drivers return JPEG bytes under a PNG-ish label; stb_image sniffs
        // the content, so the label never decides.
        std::string dataUrl = "data:image/png;base64," + base64Encode(jpg);
        std::string decoded = decodeDataUrl(dataUrl);
        is("JPEG mislabelled as PNG still decodes", !decoded.empty() && decoded == jpg);
        decodes("mislabelled JPEG", decoded);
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
        is("data-URL with no base64 marker -> empty", decodeDataUrl("https://example.com/img.png").empty());
        is("invalid base64 payload does not crash", decodeDataUrl("data:image/png;base64,!!!!").size() < 64);
    }

    return check::report("image");
}
