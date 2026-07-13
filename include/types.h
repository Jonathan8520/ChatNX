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
    std::string model       = "gpt-5.4-nano";
    std::string language    = "fr";
    std::string imageDriver = "openai-image-generation";  // Puter image-gen driver
};

struct Message {
    std::string role;      // "user" | "assistant" | "error"
    std::string text;
    std::string timestamp;
    std::string imagePath;
    Uint32 born = 0;       // SDL_GetTicks() when it first appeared on-screen; 0 = loaded from disk / settled (no intro animation)
};

// One row of the Puter metering breakdown (mirrors the dashboard's Usage Details:
// name = "provider:model:type", cost is in Puter's 1e-8 USD units).
struct UsageEntry {
    std::string name;
    double cost  = 0;   // divide by 1e8 for USD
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

enum class Screen { Chat, Options, Models, ImageEngine, Languages, Usage, ConversationMenu, ConfirmDelete, Screenshots, ImageViewer, Pairing };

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
    int    repeatDirection = 0;
    Uint32 repeatAt        = 0;

    // Async AI request
    std::atomic<bool> busy{false};
    std::mutex  resultMutex;
    bool        resultReady = false;
    std::string resultText;                        // holds the answer on success
    std::string resultImagePath;                   // set instead of resultText when the turn produced an image
    std::string pendingConvId;                     // conversation the in-flight request belongs to (result routing)
    bool        resultError = false;
    NetError    resultErrorCode = NetError::None;   // localized on the main thread
    std::string resultApiDetail;                    // Puter's raw error text, if any
    std::string status;
    int         scrollOffset = 0;
    int         selectedImageMessage = -1;
    std::string imageViewerPath;
    int         sidebarFirstIndex = 0;
    int         languageFirstIndex = 0;
    int         screenshotFirstIndex = 0;
    // Last selection per scrollable list: the viewport snaps to the selection
    // only when it actually moves (D-pad / screen entry), so touch scrolling can
    // move the view freely past the highlighted row.
    int         lastConvSel = -1;
    int         lastLangSel = -1;
    int         lastScrSel  = -1;
    std::vector<AppScreenshot> screenshotEntries;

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

    float deleteDialogScale = 0.0f;
    bool deleteDialogClosing = false;
    int deleteDialogPendingAction = 0;
    int deleteDialogSelection = 1;
    float chatFadeOpacity = 0.0f;
    Uint32 typingBorn = 0;   // SDL_GetTicks() when the current AI request started (drives the typing-dots intro)
};

struct QuotaJob {
    AppState*   state;
    std::string token;
};

struct RequestJob {
    AppState*   state;
    Config      config;
    std::vector<Message> history;
    std::string imagePath;
};

struct TranscriptionJob {
    AppState*              state;
    std::string            token;
    std::string            language;
    std::vector<uint8_t>   wavData;
};
