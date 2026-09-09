#pragma once
#include <switch.h>
#include <SDL2/SDL.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// ============================================================================
//  DATA MODEL — configuration, messages, conversations, global state.
// ============================================================================

struct Config {
    std::string token;
    std::string model       = "claude-haiku-4-5";          // cheap tier AND vision-capable (screenshots work out of the box)
    std::string language    = "en";
    // An image engine is the PAIR (driver, model): two entries in IMAGE_ENGINES
    // can share a driver and differ only by model, so neither field identifies an
    // engine on its own. Empty model = let the driver pick its own default.
    // Default is the cheapest working engine (gpt-image-1-mini, ~4 credits/image);
    // the previous default, cloudflare-image-generation, is broken server-side.
    std::string imageDriver = "openai-image-generation";
    std::string imageModel  = "";
};

struct Message {
    std::string role;      // "user" | "assistant" | "error"
    std::string text;
    std::string timestamp;
    std::string imagePath;
    // Transient, NEVER persisted: the image bytes, pre-read on the main thread so
    // the network worker embeds them without touching the (non-thread-safe) fs.
    std::string imageData;
    Uint32 born = 0;       // SDL_GetTicks() when it first appeared on-screen; 0 = loaded from disk / settled (no intro animation)
};

// One row of the Puter metering breakdown (mirrors the dashboard's Usage Details:
// name = "provider:model:type", cost is in Puter's 1e-8 USD units).
struct UsageEntry {
    std::string name;
    double cost  = 0;   // credits, as returned (was 1e-8 USD before Sept 2026)
    long   count = 0;
    long   units = 0;
};

struct AppScreenshot {
    std::string path;
    std::string label;
    bool isService;
    CapsAlbumEntry serviceEntry;
};

struct Conversation {
    std::string id;
    std::string title;
    std::string created;
    std::string updated;
    std::vector<Message> messages;
};

enum class Screen { Chat, Options, Models, ImageEngine, Languages, Usage, ConversationMenu, ConfirmDelete, Screenshots, ImageViewer, Pairing, Gallery };

// One image in the cross-conversation gallery: its file, the conversation it came
// from (for "go to chat"), and whether the AI generated it vs the user provided it.
struct GalleryImage {
    std::string path;
    std::string convId;
    bool        generated = false;
};

// A selection highlight that glides between elements instead of popping. `key`
// identifies the current context (e.g. the screen); when it changes the highlight
// snaps rather than flying across from an unrelated layout.
struct HoverAnim {
    float x = 0, y = 0, w = 0, h = 0;
    int   key = -1;
};

// Smooth image-grid view: just the pixel scroll (eased toward scrollTarget). The
// selection highlight is the shared, cross-pane `hover` (see HoverAnim).
struct GridView {
    float scroll = 0, scrollTarget = 0;   // vertical pixel offset
    int   lastSel = -1;                   // reveal-on-change trigger
};

// Network failure category. Worker threads set this code — they must NOT build a
// localized string, because uiText()'s tables are shared with (and reloaded by)
// the render thread, and that race crashed the Usage screen. The main thread
// maps the code to a message via netErrorText() when the result is displayed.
enum class NetError {
    None = 0,
    ClientInit,    // could not start the HTTPS client or the worker thread
    Network,       // transport failure (connection lost, DNS, TLS)
    Timeout,       // the request timed out
    AuthInvalid,   // 401/403 — token missing, invalid or expired
    RateLimited,   // 429 — too many requests or quota reached
    ServerDown,    // 5xx — Puter temporarily unavailable
    Rejected,      // other non-2xx — request rejected
    BadResponse,   // 2xx but the body could not be parsed
};

struct AppState {
    Config config;
    std::vector<Message> messages;
    std::vector<Conversation> conversations;
    std::string conversationId;
    std::string conversationTitle;
    std::string conversationCreated;

    Screen screen = Screen::Chat;
    Screen dialogReturnScreen = Screen::Chat;  // screen drawn behind (and restored after) the conv. modal
    int menuSelection         = 0;
    int conversationSelection = 0;
    int modelSelection        = 0;
    int imageEngineSelection  = 0;
    int languageSelection     = 0;
    int screenshotSelection   = 0;

    unsigned long requestCount    = 0;
    unsigned long estimatedTokens = 0;
    double quotaAllowance = 0;
    double quotaRemaining = 0;
    bool   quotaLoaded    = false;
    NetError    quotaErrorCode = NetError::None;  // localized on the main thread
    std::string quotaApiDetail;                   // Puter's raw error text, if any
    std::vector<UsageEntry> usageDetails;         // per-resource breakdown (guarded by quotaMutex)
    int         usageScroll = 0;                   // Usage detail list scroll offset (px)
    int         usageSortMode = 0;                 // 0 = by cost, 1 = by count, 2 = by name

    // Local Wi-Fi IP, resolved once when the pairing server starts (used by the
    // config screen and the QR downloader; avoids a socket syscall every frame).
    std::string localIP;

    // Touch input
    bool  touchActive = false;
    float lastTouchY  = 0;
    float touchStartX = 0;      // press origin; a tap resolves on release, not press
    float touchStartY = 0;
    bool  touchMoved  = false;  // set once a touch travels far enough to be a scroll

    // Inertial chat scroll: the finger sets a velocity that glides and decays
    // after release, like the FlashNX cover gallery.
    float scrollVelocity = 0.0f;   // px/frame, decays each frame once untouched
    float scrollResidue  = 0.0f;   // sub-pixel carry so slow glides still move
    int   chatMaxScroll  = 0;      // last computed max offset (set by renderApp)

    // Transient toast notification (fades in and out over the current screen).
    std::string toastText;
    Uint32      toastBorn  = 0;     // SDL_GetTicks() when shown (fade-in anchor)
    Uint32      toastUntil = 0;     // SDL_GetTicks() deadline (0 = no toast)
    SDL_Color   toastColor = {0, 240, 255, 255};

    // Navigation auto-repeat (D-pad held)
    // Auto-repeat tracked per AXIS so a diagonal stick hold keeps repeating both
    // directions (the vertical repeat no longer gets stolen by the horizontal one).
    int    repeatDirV = 0;   Uint32 repeatAtV = 0;   // up(-1)/down(1)
    int    repeatDirH = 0;   Uint32 repeatAtH = 0;   // left(-1)/right(1)

    // Async AI request
    std::atomic<bool> busy{false};
    std::mutex  resultMutex;
    bool        resultReady = false;
    std::string resultText;                        // holds the answer on success
    std::vector<unsigned char> resultImageBytes;   // raw image bytes on an image turn; the MAIN thread writes them to disk (worker never touches fs)
    std::string pendingConvId;                     // conversation the in-flight request belongs to (result routing)
    bool        resultError = false;
    NetError    resultErrorCode = NetError::None;   // localized on the main thread
    std::string resultApiDetail;                    // Puter's raw error text, if any
    std::string status;
    int         scrollOffset = 0;
    int         scrollAnimTarget = -1;             // >=0: smoothly ease scrollOffset toward this (e.g. cycling chat images); -1 = off
    int         selectedImageMessage = -1;
    std::string imageViewerPath;
    Screen      imageViewerReturn = Screen::Chat; // screen the viewer returns to on close
    std::string imageViewerTemp;                  // temp file to delete on close (album preview); empty for real message images
    int         sidebarFirstIndex = 0;
    int         languageFirstIndex = 0;
    // Last selection per scrollable list: the viewport snaps to the selection
    // only when it actually moves (D-pad / screen entry), so touch scrolling can
    // move the view freely past the highlighted row.
    int         lastConvSel = -1;
    int         lastLangSel = -1;
    std::vector<AppScreenshot> screenshotEntries;
    GridView    scrView;                // smooth scroll + gliding hover (screenshots grid)
    HoverAnim   hover;                 // one gliding selection highlight (menu lists AND sidebar; glides across the divider)
    HoverAnim   chatImgHover;          // gliding highlight over the selected chat image

    // Cross-conversation image gallery (Options -> gallery)
    std::vector<GalleryImage> galleryImages;
    int gallerySelection  = 0;
    GridView    galView;               // smooth scroll + gliding hover (gallery grid)

    // Sidebar focus & navigation
    bool sidebarActive        = false;
    int  sidebarSelection     = 1;   // 0: model, 1: list, 2: bottom buttons
    int  sidebarBottomSelection = 0; // 0: new, 1: options
    bool sidebarVisible       = true;
    int  sidebarOffset        = 0;

    // Touch feedback
    Uint32 touchFlashUntil = 0;
    int    touchFlashIndex = -1;

    // Async quota fetch
    std::atomic<bool> quotaBusy{false};
    std::mutex quotaMutex;
    bool       quotaResultReady = false;

    // Voice recording (audin capture)
    bool   recording      = false;
    bool   micAvailable   = false;
    Uint32 recordingStart = 0;
    Uint32 micCheckAt     = 0;   // throttle for USB-mic hot-plug re-detection

    // Async speech-to-text
    std::atomic<bool> sttBusy{false};
    std::mutex  sttMutex;
    bool        sttResultReady = false;
    std::string sttResultText;
    bool        sttResultError = false;
    std::string sttConvId;                          // conversation the in-flight transcription belongs to (result routing)
    std::string sttConvCreated;                     // its created-timestamp, so a discarded empty chat can be recreated

    float deleteDialogScale = 0.0f;
    bool deleteDialogClosing = false;
    int deleteDialogPendingAction = 0;
    int deleteDialogSelection = 1;
    float chatFadeOpacity = 0.0f;
    float sidebarDim   = 0.0f;    // dims the sidebar when focus is NOT in it (mirror of chatFadeOpacity)
    float viewerSlide  = 0.0f;    // horizontal slide offset for the image viewer's next/prev transition
    float viewerZoom   = 1.0f;    // image viewer zoom factor (ZR in / ZL out)
    float viewerPanX   = 0.0f;    // image viewer pan (D-pad/stick when zoomed in)
    float viewerPanY   = 0.0f;
    Uint32 typingBorn = 0;   // SDL_GetTicks() when the current AI request started (drives the typing-dots intro)
};

struct QuotaJob {
    AppState*   state;
    std::string token;
};

struct RequestJob {
    AppState*   state;
    Config      config;
    std::vector<Message> history;   // image bytes are pre-loaded into each Message on the main thread
};

struct TranscriptionJob {
    AppState*              state;
    std::string            token;
    std::string            language;
    std::vector<uint8_t>   wavData;
};
