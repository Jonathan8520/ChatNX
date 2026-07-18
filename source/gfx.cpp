#include "gfx.h"
#include "constants.h"
#include "theme.h"
#include "stb_image.h"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct TextureKey {
    std::string text;
    SDL_Color color;
    TTF_Font* font;  // the chain's primary font — see FontChain::primary()

    bool operator==(const TextureKey& o) const {
        return text == o.text &&
               color.r == o.color.r && color.g == o.color.g &&
               color.b == o.color.b && color.a == o.color.a &&
               font == o.font;
    }
};

namespace std {
    template <>
    struct hash<TextureKey> {
        size_t operator()(const TextureKey& k) const {
            size_t h1 = std::hash<std::string>{}(k.text);
            size_t h2 = ((size_t)k.color.r << 24) | ((size_t)k.color.g << 16) |
                        ((size_t)k.color.b << 8) | k.color.a;
            size_t h3 = std::hash<void*>{}(k.font);
            return h1 ^ (h2 << 1) ^ (h3 << 2);
        }
    };
}

struct TextureCacheEntry {
    SDL_Texture* texture;
    int w;
    int h;
    int ascent;
};

static std::unordered_map<TextureKey, TextureCacheEntry> g_textureCache;
static std::unordered_map<std::string, SDL_Texture*> g_imageCache;
SDL_Texture* g_dialogTexture = nullptr;

void clearTextureCache() {
    for (auto& pair : g_textureCache) {
        if (pair.second.texture) {
            SDL_DestroyTexture(pair.second.texture);
        }
    }
    g_textureCache.clear();

    for (auto& pair : g_imageCache) {
        if (pair.second) {
            SDL_DestroyTexture(pair.second);
        }
    }
    g_imageCache.clear();

    if (g_dialogTexture) {
        SDL_DestroyTexture(g_dialogTexture);
        g_dialogTexture = nullptr;
    }
}

SDL_Texture* getOrLoadImageTexture(SDL_Renderer* renderer, const std::string& path) {
    if (path.empty()) return nullptr;
    auto it = g_imageCache.find(path);
    if (it != g_imageCache.end()) return it->second;

    int w = 0, h = 0, channels = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &channels, 4); // Force RGBA
    if (!data) {
        printf("[GFX] Failed to load image %s: %s\n", path.c_str(), stbi_failure_reason());
        g_imageCache[path] = nullptr;
        return nullptr;
    }

    SDL_Surface* surface = SDL_CreateRGBSurfaceFrom(
        data, w, h, 32, w * 4,
        0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000
    );
    SDL_Texture* texture = nullptr;
    if (surface) {
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_FreeSurface(surface);
    }
    stbi_image_free(data);

    g_imageCache[path] = texture;
    return texture;
}

// ============================================================================
//  THUMBNAIL PIPELINE
//
//  Showing a gallery image is ~90% decode, not I/O: a 1024x1024 PNG expands to
//  4 MB of pixels (~50 ms on a PC, several times that on this CPU) and the 260 px
//  thumbnail keeps 6% of them. Running that on the render thread is what made the
//  grid stutter, and a RAM-only cache made every launch pay for it again.
//
//  The split is dictated by Horizon: fsdev is NOT thread-safe (see store.h and
//  net.cpp — workers here never touch files), and SDL textures belong to the
//  render thread. So:
//     main thread : all file I/O and all texture creation, sliced across frames
//                   so neither ever costs a whole frame
//     worker      : stbi_load_from_memory + downscale. Pure memory work: no
//                   files, no SDL, no uiText.
//     disk cache  : the finished thumbnail is kept as raw pixels, so every later
//                   visit — and every later launch — is one small read with no
//                   decode at all.
// ============================================================================

namespace {

constexpr size_t THUMB_READ_SLICE = 256 * 1024;   // bytes pulled off the SD per frame

// On-disk thumbnail: a small header then raw RGBA. Raw, not PNG, precisely so
// that reading it costs no decode. srcSize invalidates the entry if the source
// image is ever replaced.
struct ThumbHeader {
    char    magic[4];   // "CNT1"
    int32_t w, h;
    int64_t srcSize;
};

struct ThumbTask {
    std::string key, path;
    int    thumbWidth = 260;
    FILE*  file = nullptr;                // main thread only
    size_t readPos = 0;
    std::vector<unsigned char> bytes;     // main thread fills it, worker consumes it
    std::vector<unsigned char> rgba;      // worker fills it, main thread uploads it
    int    w = 0, h = 0;
};
using TaskPtr = std::shared_ptr<ThumbTask>;

std::deque<TaskPtr> g_toRead;                  // main thread only
std::deque<TaskPtr> g_toDecode;                // guarded by g_thumbMutex
std::deque<TaskPtr> g_decoded;                 // guarded by g_thumbMutex
std::unordered_set<std::string> g_inFlight;    // main thread only: no double queueing
std::mutex          g_thumbMutex;
SDL_Thread*         g_thumbThread = nullptr;
std::atomic<bool>   g_thumbQuit{false};

std::string thumbCachePath(const std::string& src) {
    uint64_t h = 1469598103934665603ULL;               // FNV-1a: short, stable, safe as a filename
    for (unsigned char c : src) { h ^= c; h *= 1099511628211ULL; }
    char name[32];
    snprintf(name, sizeof(name), "%016llx.thumb", (unsigned long long)h);
    return std::string(CONFIG_DIR) + "/thumbs/" + name;
}

SDL_Texture* textureFromRGBA(SDL_Renderer* r, unsigned char* px, int w, int h) {
    SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(px, w, h, 32, w * 4,
        0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000);
    if (!surf) return nullptr;
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, surf);
    SDL_FreeSurface(surf);
    return t;
}

// MAIN THREAD ONLY (fsdev).
SDL_Texture* readThumbCache(SDL_Renderer* r, const std::string& src) {
    FILE* f = fopen(thumbCachePath(src).c_str(), "rb");
    if (!f) return nullptr;
    ThumbHeader hd{};
    bool ok = fread(&hd, sizeof(hd), 1, f) == 1
              && std::memcmp(hd.magic, "CNT1", 4) == 0
              && hd.w > 0 && hd.h > 0 && hd.w <= 4096 && hd.h <= 4096;
    struct stat st;
    if (ok) ok = stat(src.c_str(), &st) == 0 && (int64_t)st.st_size == hd.srcSize;  // source replaced?
    if (!ok) { fclose(f); return nullptr; }
    std::vector<unsigned char> rgba((size_t)hd.w * hd.h * 4);
    ok = fread(rgba.data(), 1, rgba.size(), f) == rgba.size();
    fclose(f);
    return ok ? textureFromRGBA(r, rgba.data(), hd.w, hd.h) : nullptr;
}

// MAIN THREAD ONLY (fsdev).
void writeThumbCache(const std::string& src, const std::vector<unsigned char>& rgba, int w, int h) {
    mkdir(CONFIG_DIR, 0777);
    mkdir((std::string(CONFIG_DIR) + "/thumbs").c_str(), 0777);
    struct stat st;
    ThumbHeader hd{{'C', 'N', 'T', '1'}, w, h,
                   stat(src.c_str(), &st) == 0 ? (int64_t)st.st_size : 0};
    FILE* f = fopen(thumbCachePath(src).c_str(), "wb");
    if (!f) return;
    fwrite(&hd, sizeof(hd), 1, f);
    fwrite(rgba.data(), 1, rgba.size(), f);
    fclose(f);
}

// The worker. Touches nothing but its own task's memory.
int SDLCALL thumbDecodeThread(void*) {
    while (!g_thumbQuit.load()) {
        TaskPtr t;
        {
            std::lock_guard<std::mutex> lock(g_thumbMutex);
            if (!g_toDecode.empty()) { t = g_toDecode.front(); g_toDecode.pop_front(); }
        }
        if (!t) { SDL_Delay(2); continue; }   // idle poll: no condvar to get wrong

        int w = 0, h = 0, channels = 0;
        unsigned char* data = stbi_load_from_memory(t->bytes.data(), (int)t->bytes.size(),
                                                    &w, &h, &channels, 4);
        std::vector<unsigned char>().swap(t->bytes);   // drop the compressed copy now
        if (data && w > 0 && h > 0) {
            // Nearest-neighbour box downscale: a grid must not cache full-res
            // textures (one 1024x1024 RGBA is 4 MB).
            int tw = std::min(w, t->thumbWidth);
            int th = std::max(1, h * tw / w);
            t->rgba.resize((size_t)tw * th * 4);
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x) {
                    int sx = x * w / tw, sy = y * h / th;
                    std::memcpy(&t->rgba[((size_t)y * tw + x) * 4], &data[((size_t)sy * w + sx) * 4], 4);
                }
            t->w = tw; t->h = th;
        }
        if (data) stbi_image_free(data);
        std::lock_guard<std::mutex> lock(g_thumbMutex);
        g_decoded.push_back(t);
    }
    return 0;
}

void ensureThumbThread() {
    if (g_thumbThread) return;
    g_thumbQuit = false;
    // 1 MB: stb_image keeps its buffers on the heap, so this only carries the
    // decoder's own frames — unlike the curl/mbedTLS workers that need 2 MB.
    g_thumbThread = SDL_CreateThreadWithStackSize(thumbDecodeThread, "thumb-decode",
                                                  1024 * 1024, nullptr);
}

}  // namespace

// Caps how many cached thumbnails are read off the SD in one frame. Each is a
// small read and no decode, but several in the same frame would still show.
static int g_thumbBudget = 1 << 30;
void beginThumbnailFrame(int budget) { g_thumbBudget = budget; }

void pumpThumbnailPipeline(SDL_Renderer* renderer) {
    // Back-pressure: reading is several times faster than decoding, and every
    // queued task holds its whole compressed image (up to a few MB). Without this
    // a long scroll would fill the decode queue faster than the worker drains it
    // and pile those buffers up. The reads simply wait; nothing is dropped.
    size_t decodeBacklog;
    {
        std::lock_guard<std::mutex> lock(g_thumbMutex);
        decodeBacklog = g_toDecode.size();
    }

    // 1. Pull one slice off the SD. A 1-4 MB image read in one go would drop a
    //    frame by itself, so it is spread over as many frames as it takes.
    if (!g_toRead.empty() && decodeBacklog < 2) {
        TaskPtr t = g_toRead.front();
        bool failed = false;
        if (!t->file) {
            t->file = fopen(t->path.c_str(), "rb");
            long size = 0;
            if (t->file) {
                fseek(t->file, 0, SEEK_END); size = ftell(t->file); fseek(t->file, 0, SEEK_SET);
            }
            // 32 MB is far above any real screenshot or generated image; past
            // that the file is corrupt or not ours, and is not worth the RAM.
            if (!t->file || size <= 0 || size > 32 * 1024 * 1024) failed = true;
            else t->bytes.resize((size_t)size);
        }
        if (!failed) {
            size_t want = std::min(THUMB_READ_SLICE, t->bytes.size() - t->readPos);
            t->readPos += fread(t->bytes.data() + t->readPos, 1, want, t->file);
            if (t->readPos >= t->bytes.size()) {          // whole file in memory: hand it over
                fclose(t->file); t->file = nullptr;
                g_toRead.pop_front();
                std::lock_guard<std::mutex> lock(g_thumbMutex);
                g_toDecode.push_back(t);
            } else if (ferror(t->file) || feof(t->file)) {
                failed = true;
            }
        }
        if (failed) {
            if (t->file) { fclose(t->file); t->file = nullptr; }
            g_imageCache[t->key] = nullptr;   // remember the failure: don't retry every frame
            g_inFlight.erase(t->key);
            g_toRead.pop_front();
        }
    }

    // 2. Upload whatever the worker finished, and remember it on disk so this
    //    image is never decoded again.
    for (;;) {
        TaskPtr t;
        {
            std::lock_guard<std::mutex> lock(g_thumbMutex);
            if (g_decoded.empty()) break;
            t = g_decoded.front(); g_decoded.pop_front();
        }
        SDL_Texture* tex = nullptr;
        if (!t->rgba.empty()) {
            tex = textureFromRGBA(renderer, t->rgba.data(), t->w, t->h);
            writeThumbCache(t->path, t->rgba, t->w, t->h);
        }
        g_imageCache[t->key] = tex;
        g_inFlight.erase(t->key);
    }
}

void shutdownThumbnailPipeline() {
    if (g_thumbThread) {
        g_thumbQuit = true;
        SDL_WaitThread(g_thumbThread, nullptr);
        g_thumbThread = nullptr;
    }
    for (TaskPtr& t : g_toRead) if (t->file) fclose(t->file);
    g_toRead.clear();
    std::lock_guard<std::mutex> lock(g_thumbMutex);
    g_toDecode.clear();
    g_decoded.clear();
    g_inFlight.clear();
}

void requestThumbnail(const std::string& path) {
    if (path.empty()) return;
    std::string key = "thumb::" + path;
    if (g_imageCache.count(key) || g_inFlight.count(key)) return;
    struct stat st;
    if (stat(thumbCachePath(path).c_str(), &st) == 0) return;   // already on disk
    TaskPtr t = std::make_shared<ThumbTask>();
    t->key = key; t->path = path;
    g_inFlight.insert(key);
    g_toRead.push_back(t);
    ensureThumbThread();
}

SDL_Texture* getOrLoadThumbnailFromPath(SDL_Renderer* renderer, const std::string& path, int thumbWidth) {
    if (path.empty()) return nullptr;
    std::string key = "thumb::" + path;
    auto it = g_imageCache.find(key);
    if (it != g_imageCache.end()) return it->second;
    if (g_inFlight.count(key)) return nullptr;      // already on its way
    if (g_thumbBudget <= 0) return nullptr;         // try again next frame
    --g_thumbBudget;

    // Fast path: a thumbnail made on an earlier visit (or an earlier launch).
    // One small read, zero decode, so it appears this very frame.
    if (SDL_Texture* cached = readThumbCache(renderer, path)) {
        g_imageCache[key] = cached;
        return cached;
    }
    // Slow path, once per image ever: queue the read; the worker decodes it.
    TaskPtr t = std::make_shared<ThumbTask>();
    t->key = key; t->path = path; t->thumbWidth = thumbWidth;
    g_inFlight.insert(key);
    g_toRead.push_back(t);
    ensureThumbThread();
    return nullptr;
}

static std::string getThumbnailCacheKey(const AppScreenshot& entry) {
    if (entry.isService) {
        char buf[128];
        snprintf(buf, sizeof(buf), "svc_thumb_%04d%02d%02d_%02d%02d%02d_%02d",
                 entry.serviceEntry.file_id.datetime.year,
                 entry.serviceEntry.file_id.datetime.month,
                 entry.serviceEntry.file_id.datetime.day,
                 entry.serviceEntry.file_id.datetime.hour,
                 entry.serviceEntry.file_id.datetime.minute,
                 entry.serviceEntry.file_id.datetime.second,
                 entry.serviceEntry.file_id.datetime.id);
        return buf;
    } else {
        return "file_thumb_" + entry.path;
    }
}

SDL_Texture* getOrLoadScreenshotThumbnail(SDL_Renderer* renderer, const AppScreenshot& entry) {
    std::string key = getThumbnailCacheKey(entry);
    auto it = g_imageCache.find(key);
    if (it != g_imageCache.end()) return it->second;

    unsigned char* data = nullptr;
    int w = 0, h = 0, channels = 0;

    if (entry.isService) {
        Result rc = capsaInitialize();
        if (R_SUCCEEDED(rc)) {
            std::vector<unsigned char> bytes(512 * 1024); // 512 KB
            u64 actual = 0;
            rc = capsaLoadAlbumFileThumbnail(&entry.serviceEntry.file_id, &actual, bytes.data(), bytes.size());
            if (R_SUCCEEDED(rc) && actual > 0) {
                data = stbi_load_from_memory(bytes.data(), (int)actual, &w, &h, &channels, 4);
            }
            capsaExit();
        }
    } else {
        data = stbi_load(entry.path.c_str(), &w, &h, &channels, 4);
    }

    if (!data) {
        g_imageCache[key] = nullptr;
        return nullptr;
    }

    SDL_Surface* surface = SDL_CreateRGBSurfaceFrom(
        data, w, h, 32, w * 4,
        0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000
    );
    SDL_Texture* texture = nullptr;
    if (surface) {
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_FreeSurface(surface);
    }
    stbi_image_free(data);

    g_imageCache[key] = texture;
    return texture;
}

// ============================================================================
//  Per-glyph font fallback
//
//  A string is split into runs of consecutive codepoints that share the same
//  font (the first font in the chain that provides the glyph). Each run is
//  rendered on its own, then the runs are composited side by side on a shared
//  baseline. This lets a single label mix, say, Latin (Nintendo Standard) with
//  Korean (Nintendo KO) or Thai (Unifont) without any tofu.
// ============================================================================

struct TextRun {
    TTF_Font* font;
    std::string text;
};

// Decode one UTF-8 codepoint starting at s[i] and advance i past it.
static Uint32 decodeUTF8(const std::string& s, size_t& i) {
    unsigned char c = (unsigned char)s[i];
    Uint32 cp;
    int extra;
    if (c < 0x80)            { cp = c;         extra = 0; }
    else if ((c >> 5) == 0x6)  { cp = c & 0x1F; extra = 1; }
    else if ((c >> 4) == 0xE)  { cp = c & 0x0F; extra = 2; }
    else if ((c >> 3) == 0x1E) { cp = c & 0x07; extra = 3; }
    else { ++i; return 0xFFFD; }
    ++i;
    for (int k = 0; k < extra; ++k) {
        if (i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
        ++i;
    }
    return cp;
}

// Combining marks must stay with the base character's font, or an accent could
// be split onto a different font from the letter it belongs to.
static bool isCombiningMark(Uint32 cp) {
    return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE20 && cp <= 0xFE2F);
}

static TTF_Font* fontForCodepoint(const FontChain& chain, Uint32 cp) {
    for (TTF_Font* f : chain.fonts)
        if (f && TTF_GlyphIsProvided32(f, cp)) return f;
    return chain.primary();  // nobody has it: draw tofu, but stay consistent
}

static std::vector<TextRun> splitRuns(const FontChain& chain, const std::string& text) {
    std::vector<TextRun> runs;
    TTF_Font* cur = nullptr;
    size_t i = 0;
    while (i < text.size()) {
        size_t start = i;
        Uint32 cp = decodeUTF8(text, i);
        TTF_Font* f = (isCombiningMark(cp) && cur) ? cur : fontForCodepoint(chain, cp);
        if (runs.empty() || f != cur) {
            runs.push_back({f, std::string()});
            cur = f;
        }
        runs.back().text.append(text, start, i - start);
    }
    return runs;
}

void measureText(const FontChain& chain, const std::string& text, int* w, int* h) {
    int totalW = 0, maxH = 0;
    for (const TextRun& run : splitRuns(chain, text)) {
        int rw = 0, rh = 0;
        TTF_SizeUTF8(run.font, run.text.c_str(), &rw, &rh);
        totalW += rw;
        if (rh > maxH) maxH = rh;
    }
    if (maxH == 0)
        maxH = chain.primary() ? TTF_FontHeight(chain.primary()) : 0;
    if (w) *w = totalW;
    if (h) *h = maxH;
}

// ---- Bidirectional (RTL) support ------------------------------------------
// Full Unicode bidi needs FriBidi (absent from this toolchain), so we do a
// pragmatic single-level reordering that covers UI labels well: detect the base
// direction, shape each run in its own direction (HarfBuzz), and lay the runs
// out right-to-left when the base is RTL. Correct for standalone Arabic/Hebrew
// and simple mixes (an Arabic label with a Latin product name); deeply nested
// bidi is not handled.

static bool isRTLChar(Uint32 cp) {
    return (cp >= 0x0590 && cp <= 0x05FF) ||   // Hebrew
           (cp >= 0x0600 && cp <= 0x06FF) ||   // Arabic
           (cp >= 0x0700 && cp <= 0x074F) ||   // Syriac
           (cp >= 0x0750 && cp <= 0x077F) ||   // Arabic Supplement
           (cp >= 0x08A0 && cp <= 0x08FF) ||   // Arabic Extended-A
           (cp >= 0xFB1D && cp <= 0xFB4F) ||   // Hebrew presentation forms
           (cp >= 0xFB50 && cp <= 0xFDFF) ||   // Arabic presentation forms-A
           (cp >= 0xFE70 && cp <= 0xFEFF);     // Arabic presentation forms-B
}

// A run contains RTL text (runs are script-homogeneous, so any RTL char = RTL run).
static bool runIsRTL(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) if (isRTLChar(decodeUTF8(s, i))) return true;
    return false;
}

// Base paragraph direction: RTL if the first strong RTL char precedes any ASCII
// letter (matches the common "Arabic/Hebrew label, maybe a Latin name" case).
static bool baseIsRTL(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        Uint32 cp = decodeUTF8(s, i);
        if (isRTLChar(cp)) return true;
        if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) return false;
    }
    return false;
}

static void setFontDir(TTF_Font* f, bool rtl) {
#if defined(SDL_TTF_VERSION_ATLEAST) && SDL_TTF_VERSION_ATLEAST(2, 20, 0)
    TTF_SetFontDirection(f, rtl ? TTF_DIRECTION_RTL : TTF_DIRECTION_LTR);
#else
    (void)f; (void)rtl;
#endif
}

// Render `text` with per-glyph fallback (and pragmatic RTL) into one texture.
static SDL_Texture* renderChainTexture(SDL_Renderer* renderer, const FontChain& chain,
                                       const std::string& text, SDL_Color c,
                                       int* outW, int* outH, int* outAscent) {
    std::vector<TextRun> runs = splitRuns(chain, text);
    if (runs.empty()) return nullptr;
    bool baseRTL = baseIsRTL(text);

    // Fast path: a single font covers the whole string (the common case).
    if (runs.size() == 1) {
        setFontDir(runs[0].font, runIsRTL(text));
        SDL_Surface* s = TTF_RenderUTF8_Blended(runs[0].font, text.c_str(), c);
        if (!s) return nullptr;
        SDL_Texture* t = SDL_CreateTextureFromSurface(renderer, s);
        *outW = s->w;
        *outH = s->h;
        *outAscent = TTF_FontAscent(runs[0].font);
        SDL_FreeSurface(s);
        return t;
    }

    // Mixed scripts: render each run in its own direction, then composite on a
    // shared baseline. When the base is RTL, lay the runs out in reverse order.
    std::vector<SDL_Surface*> surfs;
    surfs.reserve(runs.size());
    int totalW = 0, maxAscent = 0, maxBelow = 0;
    for (const TextRun& run : runs) {
        setFontDir(run.font, runIsRTL(run.text));
        SDL_Surface* s = TTF_RenderUTF8_Blended(run.font, run.text.c_str(), c);
        surfs.push_back(s);
        if (!s) continue;
        int ascent = TTF_FontAscent(run.font);
        maxAscent = std::max(maxAscent, ascent);
        maxBelow  = std::max(maxBelow, s->h - ascent);
        totalW   += s->w;
    }

    int totalH = maxAscent + maxBelow;
    SDL_Texture* texture = nullptr;
    if (totalW > 0 && totalH > 0) {
        SDL_Surface* composite = SDL_CreateRGBSurfaceWithFormat(0, totalW, totalH, 32,
                                                               SDL_PIXELFORMAT_ARGB8888);
        if (composite) {
            SDL_FillRect(composite, nullptr, 0);  // transparent background
            int penX = 0;
            for (size_t k = 0; k < surfs.size(); ++k) {
                size_t idx = baseRTL ? surfs.size() - 1 - k : k;  // visual (L→R) order
                SDL_Surface* s = surfs[idx];
                if (!s) continue;
                SDL_Rect dst{penX, maxAscent - TTF_FontAscent(runs[idx].font), s->w, s->h};
                SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_NONE);  // copy, runs don't overlap
                SDL_BlitSurface(s, nullptr, composite, &dst);
                penX += s->w;
            }
            texture = SDL_CreateTextureFromSurface(renderer, composite);
            *outW = composite->w;
            *outH = composite->h;
            *outAscent = maxAscent;
            SDL_FreeSurface(composite);
        }
    }
    for (SDL_Surface* s : surfs) if (s) SDL_FreeSurface(s);
    return texture;
}

void drawText(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
              int x, int y, SDL_Color c, Uint8 alpha) {
    if (text.empty()) return;

    TextureKey key{text, c, font.primary()};
    auto it = g_textureCache.find(key);
    SDL_Texture* texture = nullptr;
    int w = 0, h = 0, ascent = 0;

    if (it != g_textureCache.end()) {
        texture = it->second.texture;
        w = it->second.w;
        h = it->second.h;
        ascent = it->second.ascent;
    } else {
        texture = renderChainTexture(renderer, font, text, c, &w, &h, &ascent);
        if (!texture) return;
        g_textureCache[key] = {texture, w, h, ascent};
    }

    int primaryAscent = font.primary() ? TTF_FontAscent(font.primary()) : 0;
    int offsetY = primaryAscent - ascent;

    SDL_Rect dst{x, y + offsetY, w, h};
    // Alpha mod is applied only for this copy, then reset, so the cached texture
    // stays opaque for every other (unfaded) caller this frame.
    if (alpha != 255) SDL_SetTextureAlphaMod(texture, alpha);
    SDL_RenderCopy(renderer, texture, nullptr, &dst);
    if (alpha != 255) SDL_SetTextureAlphaMod(texture, 255);
}

bool textIsRTL(const std::string& text) { return baseIsRTL(text); }

void drawTextAligned(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                     int leftX, int rightX, int y, SDL_Color c, bool rtl, Uint8 alpha) {
    if (text.empty()) return;
    if (!rtl) { drawText(renderer, font, text, leftX, y, c, alpha); return; }
    int w = 0; measureText(font, text, &w, nullptr);
    int x = rightX - w;              // pin the end of the line to the right edge
    if (x < leftX) x = leftX;        // overflow falls back to left, never off-box
    drawText(renderer, font, text, x, y, c, alpha);
}

void drawTextRTL(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                 int leftX, int rightX, int y, SDL_Color c, Uint8 alpha) {
    drawTextAligned(renderer, font, text, leftX, rightX, y, c, baseIsRTL(text), alpha);
}

void drawTextEllipsized(SDL_Renderer* renderer, const FontChain& font, const std::string& text,
                        int x, int y, int maxWidth, SDL_Color c) {
    if (text.empty()) return;
    int w = 0;
    measureText(font, text, &w, nullptr);
    if (w <= maxWidth) { drawText(renderer, font, text, x, y, c); return; }
    std::string s = text;
    while (!s.empty()) {
        s.pop_back();
        // Don't cut in the middle of a UTF-8 character.
        while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();
        std::string cand = s + "\xE2\x80\xA6";  // …
        int cw = 0;
        measureText(font, cand, &cw, nullptr);
        if (cw <= maxWidth) { drawText(renderer, font, cand, x, y, c); return; }
    }
}

// Scripts written without spaces (CJK, Thai): a whole reply is one "word", so
// space-only wrapping lets it run off the bubble. Treat each such codepoint as
// its own break opportunity. Korean is excluded on purpose — it uses spaces, so
// the space path already wraps it without breaking mid-word.
static bool isWideBreakable(Uint32 cp) {
    return (cp >= 0x3040 && cp <= 0x30FF) ||   // Hiragana + Katakana
           (cp >= 0x3400 && cp <= 0x4DBF) ||   // CJK Unified Ext. A
           (cp >= 0x4E00 && cp <= 0x9FFF) ||   // CJK Unified Ideographs
           (cp >= 0xF900 && cp <= 0xFAFF) ||   // CJK Compatibility Ideographs
           (cp >= 0xFF00 && cp <= 0xFF60) ||   // Fullwidth forms
           (cp >= 0x0E00 && cp <= 0x0E7F);     // Thai
}

std::vector<std::string> wrapText(const FontChain& font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    size_t paragraphStart = 0;
    while (paragraphStart <= text.size()) {
        size_t paragraphEnd = text.find('\n', paragraphStart);
        std::string paragraph = text.substr(paragraphStart,
            paragraphEnd == std::string::npos ? std::string::npos : paragraphEnd - paragraphStart);
        std::string line;

        // Place one word on the current line, wrapping to a new line when it no
        // longer fits. A word wider than maxWidth on its own (a spaceless CJK/Thai
        // run, or a very long URL) is hard-broken at codepoint boundaries so it can
        // never overflow the bubble. messageHeight() shares this, so height follows.
        auto place = [&](const std::string& word) {
            if (word.empty()) return;
            if (!line.empty()) {
                std::string joined = line + " " + word;
                int jw = 0; measureText(font, joined, &jw, nullptr);
                if (jw <= maxWidth) { line = joined; return; }
                lines.push_back(line);
                line.clear();
            }
            int ww = 0; measureText(font, word, &ww, nullptr);
            if (ww <= maxWidth) { line = word; return; }
            // Too wide even alone: cut it into codepoint-aligned chunks that fit.
            size_t start = 0;
            while (start < word.size()) {
                size_t i = start, lastFit = start;
                while (i < word.size()) {
                    size_t save = i;
                    decodeUTF8(word, i);   // advance one codepoint
                    int cw = 0; measureText(font, word.substr(start, i - start), &cw, nullptr);
                    if (cw > maxWidth) { i = save; break; }
                    lastFit = i;
                }
                if (lastFit == start) decodeUTF8(word, lastFit);  // force ≥1 cp, no infinite loop
                lines.push_back(word.substr(start, lastFit - start));
                start = lastFit;
            }
            // Keep the trailing chunk as the live line so later words can join it.
            if (!lines.empty()) { line = lines.back(); lines.pop_back(); }
        };

        size_t pos = 0;
        while (pos < paragraph.size()) {
            while (pos < paragraph.size() && paragraph[pos] == ' ') ++pos;
            if (pos >= paragraph.size()) break;
            // A word runs until the next space, but a spaceless CJK/Thai codepoint
            // ends it too, so those scripts break per character instead of never.
            size_t wordStart = pos, i = pos;
            Uint32 first = decodeUTF8(paragraph, i);
            if (isWideBreakable(first)) {
                pos = i;  // single wide codepoint is its own word
            } else {
                size_t j = i;
                while (j < paragraph.size()) {
                    size_t save = j;
                    Uint32 c = decodeUTF8(paragraph, j);
                    if (c == ' ' || isWideBreakable(c)) { j = save; break; }
                }
                pos = j;
            }
            place(paragraph.substr(wordStart, pos - wordStart));
        }
        if (!line.empty()) lines.push_back(line);
        else if (paragraph.empty()) lines.push_back("");
        if (paragraphEnd == std::string::npos) break;
        paragraphStart = paragraphEnd + 1;
    }
    return lines;
}

void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(renderer, &rect);
}

// Anti-aliased quarter disc (coverage-based) for a filled corner.
static void aaFillCorner(SDL_Renderer* renderer, int bx, int by, int rad,
                         double cx, double cy, SDL_Color c) {
    for (int py = by; py < by + rad; ++py) {
        for (int px = bx; px < bx + rad; ++px) {
            double dx = px + 0.5 - cx, dy = py + 0.5 - cy;
            double dist = std::sqrt(dx * dx + dy * dy);
            double cov = 0.5 + (rad - dist);
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, (Uint8)(c.a * cov));
            SDL_RenderDrawPoint(renderer, px, py);
        }
    }
}

void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) { fillRect(renderer, x, y, w, h, c); return; }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);

    SDL_Rect rects[3] = {
        {x + r, y, w - 2 * r, h},
        {x, y + r, r, h - 2 * r},
        {x + w - r, y + r, r, h - 2 * r}
    };
    SDL_RenderFillRects(renderer, rects, 3);

    aaFillCorner(renderer, x,         y,         r, x + r,     y + r,     c);  // top-left
    aaFillCorner(renderer, x + w - r, y,         r, x + w - r, y + r,     c);  // top-right
    aaFillCorner(renderer, x,         y + h - r, r, x + r,     y + h - r, c);  // bottom-left
    aaFillCorner(renderer, x + w - r, y + h - r, r, x + w - r, y + h - r, c);  // bottom-right
}

// Anti-aliased quarter arc for a rounded outline.
static void aaStrokeCorner(SDL_Renderer* renderer, int bx, int by, int rad,
                           double cx, double cy, SDL_Color c) {
    for (int py = by; py < by + rad; ++py) {
        for (int px = bx; px < bx + rad; ++px) {
            double dx = px + 0.5 - cx, dy = py + 0.5 - cy;
            double dist = std::sqrt(dx * dx + dy * dy);
            double cov = 1.0 - std::fabs(dist - rad);
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, (Uint8)(c.a * cov));
            SDL_RenderDrawPoint(renderer, px, py);
        }
    }
}

void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) {
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
        SDL_Rect rect{x, y, w, h};
        SDL_RenderDrawRect(renderer, &rect);
        return;
    }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);

    SDL_RenderDrawLine(renderer, x + r, y,         x + w - r - 1, y);
    SDL_RenderDrawLine(renderer, x + r, y + h - 1, x + w - r - 1, y + h - 1);
    SDL_RenderDrawLine(renderer, x,         y + r, x,         y + h - r - 1);
    SDL_RenderDrawLine(renderer, x + w - 1, y + r, x + w - 1, y + h - r - 1);

    aaStrokeCorner(renderer, x,         y,         r, x + r,     y + r,     c);
    aaStrokeCorner(renderer, x + w - r, y,         r, x + w - r, y + r,     c);
    aaStrokeCorner(renderer, x,         y + h - r, r, x + r,     y + h - r, c);
    aaStrokeCorner(renderer, x + w - r, y + h - r, r, x + w - r, y + h - r, c);
}

void drawButtonIcon(SDL_Renderer* renderer, const FontChain& font, const std::string& label,
                    int cx, int cy, SDL_Color bg) {
    int r = 13;
    fillRoundedRect(renderer, cx - r, cy - r, r * 2, r * 2, r, bg);
    int w = 0, h = 0;
    measureText(font, label, &w, &h);
    drawText(renderer, font, label, cx - w / 2, cy - h / 2 - 1, Theme::textPrimary);
}

void drawShoulderButtonIcon(SDL_Renderer* renderer, const FontChain& font, const std::string& label,
                            int cx, int cy, SDL_Color bg) {
    int w = 32, h = 18;
    fillRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, bg);
    drawRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, Theme::accentMuted);
    int tw = 0, th = 0;
    measureText(font, label, &tw, &th);
    drawText(renderer, font, label, cx - tw / 2, cy - th / 2 - 1, Theme::textPrimary);
}

void drawSwitchActionButton(SDL_Renderer* renderer, const FontChain& font, const std::string& btnText,
                            const std::string& labelText, int x, int y, int w, int h,
                            SDL_Color btnBg, bool focused) {
    fillRoundedRect(renderer, x, y, w, h, 8, focused ? Theme::bgHover : Theme::bgCard);
    drawRoundedRect(renderer, x, y, w, h, 8, focused ? Theme::accentCyan : Theme::accentMuted);

    int cy = y + h / 2;
    drawButtonIcon(renderer, font, btnText, x + 24, cy, btnBg);
    drawTextEllipsized(renderer, font, labelText, x + 48, cy - 9, w - 56, Theme::textPrimary);
}

// True rendered bubble height (matches ui.cpp): 32 header/padding + text lines,
// plus the image thumbnail when present. Callers add the 15 px inter-bubble gap.
// On-screen size of a chat-bubble image: aspect-ratio preserved within a max box
// (no more stretching to a fixed 300x169, which squashed non-16:9 images). Falls
// back to a 16:9 guess until the texture is cached, so the layout stays stable.
void chatImageSize(const std::string& path, int& outW, int& outH) {
    const int maxW = 300, maxH = 280;
    int iw = 0, ih = 0;
    auto it = g_imageCache.find(path);
    if (it != g_imageCache.end() && it->second) SDL_QueryTexture(it->second, nullptr, nullptr, &iw, &ih);
    if (iw <= 0 || ih <= 0) { outW = maxW; outH = 169; return; }   // default 16:9 until loaded
    float scale = std::min((float)maxW / (float)iw, (float)maxH / (float)ih);
    outW = std::max(1, (int)(iw * scale));
    outH = std::max(1, (int)(ih * scale));
}

int messageHeight(const FontChain& font, const Message& message, int width) {
    int height = 32 + (int)wrapText(font, message.text, width - 36).size() * 27;
    if (!message.imagePath.empty()) {
        int iw = 0, ih = 0;
        chatImageSize(message.imagePath, iw, ih);
        height += ih + 15;
    }
    return height;
}

void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH,
                   int contentH, int scrollOffset) {
    if (contentH <= viewH) return;
    int trackH = viewH - 20;
    int thumbH = std::max(30, trackH * viewH / contentH);
    int maxScroll = contentH - viewH;
    int thumbY = 10 + (scrollOffset * (trackH - thumbH)) / std::max(1, maxScroll);

    fillRoundedRect(renderer, x, viewY + 10, Theme::scrollW, trackH, Theme::scrollW / 2, Theme::scrollTrack);
    fillRoundedRect(renderer, x, viewY + thumbY, Theme::scrollW, thumbH, Theme::scrollW / 2, Theme::scrollThumb);
}
