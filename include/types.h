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
    // "auto" (MODEL_AUTO) = kilo-auto/free for text turns and an automatically
    // chosen free vision model for turns that carry a screenshot. Anything else
    // is a free model ID from the Kilo catalog that the user picked.
    std::string model          = "auto";
    std::string language       = "en";
    bool        noticeAccepted = false;   // the first-launch privacy notice was acknowledged
    // Transient, NEVER persisted: loadConfig() dropped or reset something (a 1.x
    // Puter token, a model that is not a free Kilo ID...). The main thread saves
    // right away so the old values leave the SD card.
    bool        dirty          = false;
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

// One free model from Kilo Gateway's catalog (GET /models, isFree == true).
struct ModelInfo {
    std::string id;
    std::string name;
    bool        imageInput = false;   // architecture.input_modalities has "image"
    bool        tools      = false;   // supported_parameters has "tools"
};

// The free models as last known: fetched at startup, cached on the SD card.
// Empty when neither the network nor the cache has provided it yet; every
// consumer then falls back to the last-resort IDs in constants.h.
struct ModelCatalog {
    std::vector<ModelInfo>   models;      // catalog order
    std::vector<std::string> autoModels;  // what kilo-auto/free routes to (autoRouting.models)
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

enum class Screen { Chat, Options, Models, Languages, ConversationMenu, ConfirmDelete, Screenshots, ImageViewer, Gallery };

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
// the render thread, and that race crashed the (since removed) Usage screen. The main thread
// maps the code to a message via netErrorText() when the result is displayed.
enum class NetError {
    None = 0,
    ClientInit,    // could not start the HTTPS client or the worker thread
    Network,       // transport failure (connection lost, DNS, TLS)
    Timeout,       // the request timed out
    ServiceRefused,// 401/403 — the free service refused anonymous access
    ModelNotFree,  // the model the user picked is no longer a free one
    RateLimited,   // 429 — the per-connection limit was reached
    ServerDown,    // 5xx — the service is temporarily unavailable
    Rejected,      // other non-2xx — request rejected
    BadResponse,   // 2xx but the body could not be parsed
    ImageCooldown, // the free image service allows one picture per 45 s; the wait is in seconds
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
    int languageSelection     = 0;
    int screenshotSelection   = 0;

    unsigned long requestCount    = 0;
    unsigned long estimatedTokens = 0;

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
    std::string resultApiDetail;                    // the service's raw error text, if any
    bool        resultModelReset = false;           // the picked model stopped being free: switch the setting back to auto
    int         resultWaitSeconds = 0;              // ImageCooldown: seconds until the next free image
    // SDL_GetTicks() before which no picture is requested (the free image
    // service's spacing). Written by the worker after each attempt.
    std::atomic<Uint32> nextImageAt{0};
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
    NetError    sttErrorCode = NetError::None;      // localized on the main thread
    std::string sttConvId;                          // conversation the in-flight transcription belongs to (result routing)
    std::string sttConvCreated;                     // its created-timestamp, so a discarded empty chat can be recreated

    // Free-model catalog. `catalog` is the MAIN thread's copy (cache, then the
    // fresh download); the worker hands its result over through catalogFetched.
    ModelCatalog      catalog;
    std::atomic<bool> catalogBusy{false};
    std::mutex        catalogMutex;
    bool              catalogReady = false;   // a fetch finished (success or not)
    bool              catalogOk    = false;   // ...and produced a catalog
    ModelCatalog      catalogFetched;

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

struct RequestJob {
    AppState*   state;
    Config      config;
    std::vector<Message> history;   // image bytes are pre-loaded into each Message on the main thread
    ModelCatalog catalog;           // a copy: the main thread may replace state.catalog meanwhile
};

struct TranscriptionJob {
    AppState*              state;
    std::string            language;
    std::vector<uint8_t>   wavData;
};
