#include "app.h"
#include "album.h"
#include "audio.h"
#include "catalog.h"
#include "constants.h"
#include "gfx.h"
#include "i18n.h"
#include "keyboard.h"
#include "net.h"
#include "store.h"
#include "stt.h"
#include "theme.h"
#include "util.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>

using namespace Layout;

// ---- Navigation helpers --------------------------------------------------------

// Per-axis auto-repeat: up/down and left/right repeat independently, so a
// diagonal stick hold keeps stepping vertically.
static bool repeatAxis(u64 down, u64 held, u64 mask, int dir, int& axisDir, Uint32& axisAt) {
    Uint32 now = SDL_GetTicks();
    if (down & mask) {
        axisDir = dir;
        axisAt = now + 360;
        return true;
    }
    if ((held & mask) && axisDir == dir && now >= axisAt) {
        axisAt = now + 90;
        return true;
    }
    return false;
}

static const u64 UP_MASK    = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
static const u64 DOWN_MASK  = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
static const u64 LEFT_MASK  = HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft;
static const u64 RIGHT_MASK = HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight;

struct Nav {
    u64  down = 0, held = 0;
    bool up = false, dn = false, left = false, right = false;   // with auto-repeat
};

static bool selectedImageIsValid(const AppState& state) {
    return state.selectedImageMessage >= 0 &&
           state.selectedImageMessage < (int)state.messages.size() &&
           !state.messages[state.selectedImageMessage].imagePath.empty();
}

// Next/previous image message from `from` (dir +1/-1), wrapping.
static int stepImageMessage(const AppState& state, int from, int dir) {
    int count = (int)state.messages.size();
    if (count == 0) return -1;
    for (int step = 1; step <= count; ++step) {
        int idx = ((from + dir * step) % count + count) % count;
        if (!state.messages[idx].imagePath.empty()) return idx;
    }
    return -1;
}

// The nearest image message before (dir -1) or after (dir +1) `from`, without
// wrapping; -1 if there is none.
static int adjacentImage(const AppState& state, int from, int dir) {
    for (int i = from + dir; i >= 0 && i < (int)state.messages.size(); i += dir)
        if (!state.messages[i].imagePath.empty()) return i;
    return -1;
}

static int countImageMessages(const AppState& state) {
    int n = 0;
    for (const Message& m : state.messages) if (!m.imagePath.empty()) ++n;
    return n;
}

static bool currentIsSaved(const AppState& state) {
    for (const Conversation& c : state.conversations)
        if (c.id == state.conversationId) return true;
    return false;
}

// Scrolls the chat so the selected image is in view (gently when `smooth`).
static void revealSelectedImage(AppState& state, bool smooth) {
    int top = 0, h = 0;
    if (!uiChatImageSpan(state, state.selectedImageMessage, top, h)) return;
    int viewH = uiChatViewHeight();
    int target = state.scrollOffset;
    if (top < state.scrollOffset + 10)                 target = std::max(0, top - 10);
    else if (top + h > state.scrollOffset + viewH - 10) target = std::max(0, top + h - viewH + 10);
    if (smooth) { state.scrollAnimTarget = target; state.scrollVelocity = 0; }
    else        { state.scrollOffset = target; state.scrollAnimTarget = -1; }
}

// Grid DOWN: one row straight down, or onto the last image when the last row
// is too short to have a cell below.
static int gridDown(int selection, int total) {
    if (selection + gridCols < total)                      return selection + gridCols;
    if (selection / gridCols < (total - 1) / gridCols)     return total - 1;
    return selection;
}

static float gridMaxScroll(int total) {
    int rows = (total + gridCols - 1) / gridCols;
    return std::max(0.0f, (float)(rows * gridStep - gridGap + 30 - gridViewH));
}

// Eases a grid's scroll toward its selection (revealing it when it moves).
static void animateGrid(int total, int selection, GridView& v) {
    if (selection != v.lastSel) {
        float top = (float)((selection / gridCols) * gridStep + gridTop - gridViewY - 15);
        float bot = top + tileH + 30;
        if (top < v.scrollTarget)                   v.scrollTarget = top;
        else if (bot > v.scrollTarget + gridViewH)  v.scrollTarget = bot - gridViewH;
        v.lastSel = selection;
    }
    v.scrollTarget = std::max(0.0f, std::min(v.scrollTarget, gridMaxScroll(total)));
    v.scroll += (v.scrollTarget - v.scroll) * 0.28f;
    if (std::fabs(v.scroll - v.scrollTarget) < 0.5f) v.scroll = v.scrollTarget;
}

static void gridNav(const Nav& n, int total, int& sel) {
    if (total <= 0) return;
    if (n.up && sel >= gridCols)                 sel -= gridCols;
    if (n.dn)                                    sel = gridDown(sel, total);
    if (n.left && sel % gridCols != 0)           sel -= 1;
    if (n.right && sel + 1 < total && (sel + 1) % gridCols != 0) sel += 1;
    sel = std::max(0, std::min(sel, total - 1));
}

static void openViewer(AppState& state, const std::string& path, Screen from, const std::string& temp) {
    state.imageViewerPath   = path;
    state.imageViewerTemp   = temp;
    state.imageViewerReturn = from;
    state.viewerZoom = 1.0f; state.viewerPanX = 0.0f; state.viewerPanY = 0.0f;
    state.viewerActiveAt = SDL_GetTicks();
    state.screen = Screen::ImageViewer;
}

// ---- Actions ------------------------------------------------------------------

void applyTheme(AppState& state) {
    const std::string& t = state.config.theme;
    bool dark = t == "dark" || (t != "light" && state.systemDark);
    if (setPaletteDark(dark)) clearTextCache();
}

static void focusSidebar(AppState& state) {
    if (!state.sidebarVisible) return;
    state.sidebarActive = true;
    state.selectedImageMessage = -1;
    state.sidebarOnNew = !currentIsSaved(state) || state.conversations.empty();
    if (!state.sidebarOnNew) updateSelectionToCurrent(state);
}

static void newConversation(AppState& state) {
    if (state.busy.load()) return;
    beginConversation(state);
    state.screen = Screen::Chat;
    state.sidebarActive = false;
}

// Sends what the user typed (or dictated) in the chat on screen.
static void sendUserMessage(AppState& state, const std::string& text, const std::string& image = std::string()) {
    if (state.messages.empty())
        state.conversationTitle = image.empty() ? titleFromText(text)
                                                : std::string(uiText(state.config, "capture_title"));
    state.messages.push_back({"user", text, nowText(), image});
    state.messages.back().born = SDL_GetTicks();
    storeCurrentConversation(state);
    state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
    state.selectedImageMessage = -1;
    if (image.empty()) startSmartRequest(state);
    else               startRequest(state, image);
}

static void writeMessage(AppState& state) {
    if (state.busy.load() || state.recording || state.sttBusy.load()) return;
    std::string input;
    if (openKeyboard(state.config, input)) sendUserMessage(state, input);
}

// The last answer failed: drop the error and ask again. Not while a dictation
// is on its way: its message would land after this request had started.
static void retryLast(AppState& state) {
    if (state.busy.load() || state.recording || state.sttBusy.load()) return;
    if (state.messages.empty() || state.messages.back().role != "error") return;
    while (!state.messages.empty() && state.messages.back().role == "error") state.messages.pop_back();
    storeCurrentConversation(state);
    if (state.messages.empty() || state.messages.back().role != "user") return;
    std::string image = state.messages.back().imagePath;
    state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
    if (image.empty()) startSmartRequest(state);
    else               startRequest(state, image);
}

// Asks a question about an extracted capture. Returns false if the keyboard
// was cancelled (the copy is then removed).
static bool analyzeCapture(AppState& state, const std::string& image) {
    std::string question;
    if (!openKeyboard(state.config, question)) {
        remove(image.c_str());
        forgetImage(image);
        return false;
    }
    state.screen = Screen::Chat;
    state.sidebarActive = false;
    sendUserMessage(state, question, image);
    return true;
}

static void goToImageConversation(AppState& state, const GalleryImage& gi) {
    int idx = -1;
    for (int i = 0; i < (int)state.conversations.size(); ++i)
        if (state.conversations[i].id == gi.convId) { idx = i; break; }
    if (idx < 0) return;
    loadConversation(state, idx);
    state.screen = Screen::Chat;
    state.sidebarActive = false;
    for (int i = 0; i < (int)state.messages.size(); ++i)
        if (state.messages[i].imagePath == gi.path) { state.selectedImageMessage = i; break; }
    state.revealImageNextFrame = true;   // the layout of this chat exists after the next draw
}

// Every image across all conversations, newest first.
static void buildGalleryList(AppState& state) {
    storeCurrentConversation(state);
    state.galleryImages.clear();
    for (const auto& c : state.conversations)
        for (auto it = c.messages.rbegin(); it != c.messages.rend(); ++it)
            if (!it->imagePath.empty())
                state.galleryImages.push_back({it->imagePath, c.id, it->role == "assistant"});
}

static std::string lowerAscii(std::string s) {
    for (char& ch : s) ch = (char)std::tolower((unsigned char)ch);
    return s;
}

static void keepPickerSelectionVisible(AppState& state) {
    if (state.pickerSel < state.pickerFirst) state.pickerFirst = state.pickerSel;
    while (state.pickerSel >= state.pickerFirst + uiPickerVisibleRows(state)) ++state.pickerFirst;
}

// The picker's rows: Auto, then the free models by name. The selection stays
// on `selectedId` (Auto if it is not listed).
static void buildModelRows(AppState& state, const std::string& selectedId) {
    state.pickerModels.clear();
    for (const ModelInfo& m : state.catalog.models)
        if (m.id != TEXT_MODEL_AUTO) state.pickerModels.push_back(m);   // that one is what "Auto" means
    std::stable_sort(state.pickerModels.begin(), state.pickerModels.end(),
                     [](const ModelInfo& a, const ModelInfo& b) { return lowerAscii(a.name) < lowerAscii(b.name); });
    state.pickerSel = 0;
    for (int i = 0; i < (int)state.pickerModels.size(); ++i)
        if (state.pickerModels[i].id == selectedId) state.pickerSel = i + 1;
    // A shorter list than the one scrolled through: no scrolling past its end.
    state.pickerFirst = std::max(0, std::min(state.pickerFirst, uiPickerMaxFirst(state)));
    keepPickerSelectionVisible(state);
}

static void openModelPicker(AppState& state) {
    // The list could not be downloaded at startup (offline then?): try again.
    if (!state.catalogFresh) startCatalogFetch(state);
    state.pickerReturn = Screen::Options;
    state.screen = Screen::Models;
    state.pickerFirst = 0;
    buildModelRows(state, state.config.model);
}

static void openLanguagePicker(AppState& state) {
    state.pickerSel = 0;
    for (int i = 0; i < LANGUAGE_COUNT; ++i)
        if (state.config.language == LANGUAGES[i].code) state.pickerSel = i;
    state.pickerReturn = Screen::Options;
    state.screen = Screen::Languages;
    state.pickerFirst = 0;
    keepPickerSelectionVisible(state);
}

// Index of a conversation in the list, -1 if it is not (or no longer) there.
static int conversationIndex(const AppState& state, const std::string& id) {
    for (int i = 0; i < (int)state.conversations.size(); ++i)
        if (state.conversations[i].id == id) return i;
    return -1;
}

// Saving the current chat moves it to the top and the selection with it.
// While the user is browsing the sidebar, the focus must stay on the row they
// chose instead: Y then Delete would otherwise hit the chat they talk in.
static std::string focusedConversationId(const AppState& state) {
    int sel = state.conversationSelection;
    if (!state.sidebarActive || state.sidebarOnNew || sel < 0 || sel >= (int)state.conversations.size())
        return {};
    return state.conversations[sel].id;
}

static void refocusConversation(AppState& state, const std::string& id) {
    if (id.empty()) return;
    int i = conversationIndex(state, id);
    if (i >= 0) state.conversationSelection = i;
}

static void deleteConversation(AppState& state, const std::string& id) {
    int i = conversationIndex(state, id);
    if (i < 0) return;
    const Conversation& target = state.conversations[i];
    for (const auto& m : target.messages)
        if (!m.imagePath.empty()) { remove(m.imagePath.c_str()); forgetImage(m.imagePath); }
    bool wasCurrent = target.id == state.conversationId;
    if (target.id == state.sttConvId) state.sttDropped = true;   // a dictation for it is discarded
    state.conversations.erase(state.conversations.begin() + i);
    saveConversations(state.conversations);
    if (wasCurrent) {
        state.messages.clear();
        state.conversationId = newId();
        state.conversationTitle.clear();   // drawn as "New conversation" in the current language
        state.conversationCreated = nowText();
        state.selectedImageMessage = -1;
    }
    state.conversationSelection = std::min(i, std::max(0, (int)state.conversations.size() - 1));
    state.sidebarOnNew = state.conversations.empty();
}

// ---- Touch --------------------------------------------------------------------

// A tap: act on what was drawn there. Most taps become the button the same
// action has, so both paths run the same code below.
static void handleTap(AppState& state, int x, int y, u64& down) {
    if (state.recording) {   // only the footer (B: cancel) while R is held
        HitRegion h = uiHitTest(x, y);
        if (h.kind == Hit::Button) down |= (u64)(unsigned)h.index;
        return;
    }
    if (state.screen == Screen::ImageViewer) {
        state.viewerActiveAt = SDL_GetTicks();
        bool browsable = state.imageViewerReturn == Screen::Screenshots ||
                         state.imageViewerReturn == Screen::Gallery ||
                         (state.imageViewerReturn == Screen::Chat && countImageMessages(state) > 1);
        HitRegion h = uiHitTest(x, y);
        if (h.kind == Hit::Button)                        down |= (u64)(unsigned)h.index;
        else if (browsable && x < screenW / 5)            down |= HidNpadButton_Left;
        else if (browsable && x > screenW * 4 / 5)        down |= HidNpadButton_Right;
        else                                              down |= HidNpadButton_B;
        return;
    }
    HitRegion h = uiHitTest(x, y);
    switch (h.kind) {
    case Hit::None: break;
    case Hit::Button:       down |= (u64)(unsigned)h.index; break;
    case Hit::SidebarNew:   state.sidebarActive = true; state.sidebarOnNew = true; down |= HidNpadButton_A; break;
    case Hit::SidebarConv:
        state.sidebarActive = true; state.sidebarOnNew = false;
        state.conversationSelection = h.index;
        down |= HidNpadButton_A;
        break;
    case Hit::Compose:
        state.sidebarActive = false; state.selectedImageMessage = -1;
        down |= HidNpadButton_A;
        break;
    case Hit::ChatImage:
        if (h.index >= 0 && h.index < (int)state.messages.size()) {
            state.sidebarActive = false;
            state.selectedImageMessage = h.index;
            openViewer(state, state.messages[h.index].imagePath, Screen::Chat, "");
        }
        break;
    case Hit::ChatRetry:
        state.sidebarActive = false; state.selectedImageMessage = -1;
        down |= HidNpadButton_Y;
        break;
    case Hit::Option:       state.menuSelection = h.index; down |= HidNpadButton_A; break;
    case Hit::PickerRow:    state.pickerSel = h.index; down |= HidNpadButton_A; break;
    case Hit::PickerOutside: down |= HidNpadButton_B; break;
    case Hit::DialogButton: state.dialogSelection = h.index; down |= HidNpadButton_A; break;
    case Hit::NoticeButton: down |= HidNpadButton_A; break;
    case Hit::Tile: {
        // First tap selects, a second one opens: choosing a screenshot starts
        // the keyboard, which a stray touch should not do.
        int& sel = state.screen == Screen::Gallery ? state.gallerySelection : state.screenshotSelection;
        if (sel == h.index) down |= HidNpadButton_A;
        else sel = h.index;
        break;
    }
    }
}

static void handleDrag(AppState& state, float dyPx, ScrollArea area) {
    switch (area) {
    case ScrollArea::Chat:
        state.scrollResidue -= dyPx;
        { int step = (int)state.scrollResidue; state.scrollOffset += step; state.scrollResidue -= step; }
        state.scrollVelocity = state.scrollVelocity * 0.5f - dyPx * 0.5f;
        break;
    case ScrollArea::Sidebar: {
        state.dragAccum -= dyPx / (float)rowH;
        int step = (int)state.dragAccum;
        if (step) {
            int maxFirst = std::max(0, (int)state.conversations.size() - sideVisible);
            state.sidebarFirstIndex = std::max(0, std::min(state.sidebarFirstIndex + step, maxFirst));
            state.dragAccum -= step;
        }
        break;
    }
    case ScrollArea::Picker: {
        state.dragAccum -= dyPx / (float)pickRowH;
        int step = (int)state.dragAccum;
        if (step) {
            state.pickerFirst = std::max(0, std::min(state.pickerFirst + step, uiPickerMaxFirst(state)));
            state.dragAccum -= step;
        }
        break;
    }
    case ScrollArea::Grid: {
        bool gal = state.screen == Screen::Gallery;
        GridView& v = gal ? state.galView : state.scrView;
        int total = gal ? (int)state.galleryImages.size() : (int)state.screenshotEntries.size();
        v.scroll = std::max(0.0f, std::min(v.scroll - dyPx, gridMaxScroll(total)));
        v.scrollTarget = v.scroll;
        break;
    }
    case ScrollArea::None: break;
    }
}

static ScrollArea g_dragArea = ScrollArea::None;

static void pollTouch(AppState& state, u64& down) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_FINGERDOWN) {
            state.touchActive = true;
            state.lastTouchY  = event.tfinger.y;
            state.touchStartX = event.tfinger.x;
            state.touchStartY = event.tfinger.y;
            state.touchMoved  = false;
            state.dragAccum   = 0.0f;
            state.scrollVelocity = 0.0f;
            state.scrollAnimTarget = -1;
            g_dragArea = uiScrollAreaAt(state, (int)(event.tfinger.x * screenW), (int)(event.tfinger.y * screenH));
        } else if (event.type == SDL_FINGERMOTION && state.touchActive) {
            float dyPx = (event.tfinger.y - state.lastTouchY) * screenH;
            state.lastTouchY = event.tfinger.y;
            if (std::fabs(event.tfinger.x - state.touchStartX) * screenW > 12.0f ||
                std::fabs(event.tfinger.y - state.touchStartY) * screenH > 12.0f)
                state.touchMoved = true;
            if (state.touchMoved) handleDrag(state, dyPx, g_dragArea);
        } else if (event.type == SDL_FINGERUP) {
            bool wasTap = state.touchActive && !state.touchMoved;
            state.touchActive = false;
            if (wasTap) handleTap(state, (int)(state.touchStartX * screenW), (int)(state.touchStartY * screenH), down);
        }
    }
}

// ---- Screens ----------------------------------------------------------------------

static bool handleNotice(AppState& state, const Nav& n) {
    if (n.down & HidNpadButton_A) {
        if (!state.noticeFromAbout) {
            state.config.noticeAccepted = true;
            saveConfig(state.config);
            state.screen = Screen::Chat;
            startCatalogFetch(state);   // nothing is sent before the notice is accepted
        } else {
            state.screen = Screen::Options;
        }
        state.noticeFromAbout = false;
    } else if (state.noticeFromAbout && (n.down & HidNpadButton_B)) {
        state.screen = Screen::Options;
        state.noticeFromAbout = false;
    } else if (!state.noticeFromAbout && (n.down & HidNpadButton_Plus)) {
        return false;   // declined: quit without having sent anything
    }
    return true;
}

static void stopRecording(AppState& state, bool sendIt) {
    std::vector<uint8_t> wav = audioStopCapture();
    state.recording = false;
    if (!sendIt) return;
    if (!wav.empty()) startTranscription(state, std::move(wav));
    // Empty = no usable input: the console's phantom input device with no
    // real microphone, or pure silence.
    else showToast(state, uiText(state.config, "mic_no_device"));
}

static void handleChat(AppState& state, const Nav& n) {
    const u64 down = n.down, held = n.held;
    bool idle = !state.busy.load() && !state.recording && !state.sttBusy.load();

    // While R is held, the recording owns the controls: release R (or reach
    // the cap) to send it, B to drop it. Nothing else may move the focus or
    // the conversation the clip belongs to.
    if (state.recording) {
        if (down & HidNpadButton_B) stopRecording(state, false);
        else if (!(held & HidNpadButton_R)
                 || SDL_GetTicks() - state.recordingStart > (Uint32)MIC_MAX_SECONDS * 1000)
            stopRecording(state, true);
        return;
    }

    if (down & HidNpadButton_Plus) { state.screen = Screen::Options; state.menuSelection = 0; state.sidebarActive = false; return; }
    if ((down & HidNpadButton_X) && !state.recording) { newConversation(state); return; }
    if (down & HidNpadButton_Minus) {
        state.sidebarVisible = !state.sidebarVisible;
        if (!state.sidebarVisible) state.sidebarActive = false;
    }

    if (state.sidebarActive) {
        int count = (int)state.conversations.size();
        if (n.up) {
            if (!state.sidebarOnNew) {
                if (state.conversationSelection > 0) state.conversationSelection--;
                else state.sidebarOnNew = true;
            }
        }
        if (n.dn) {
            if (state.sidebarOnNew) { if (count > 0) { state.sidebarOnNew = false; state.conversationSelection = 0; } }
            else if (state.conversationSelection < count - 1) state.conversationSelection++;
        }
        if (down & HidNpadButton_A) {
            if (state.sidebarOnNew) newConversation(state);
            else if (state.conversationSelection >= 0 && state.conversationSelection < count) {
                loadConversation(state, state.conversationSelection);
                state.sidebarActive = false;
            }
        } else if ((down & HidNpadButton_Y) && !state.sidebarOnNew
                   && state.conversationSelection >= 0 && state.conversationSelection < count) {
            state.menuConvId = state.conversations[state.conversationSelection].id;
            state.pickerReturn = Screen::Chat;
            state.screen = Screen::ConversationMenu;
            state.pickerSel = 0; state.pickerFirst = 0;
        } else if (down & (HidNpadButton_B | RIGHT_MASK)) {
            state.sidebarActive = false;
            state.repeatDirH = 0;
        }
        return;
    }

    // The chat pane: the compose field, or an image, has the focus. Right
    // from the field picks the newest image; then up/right go to older ones,
    // down/left to newer ones and back to the field.
    if (!selectedImageIsValid(state)) state.selectedImageMessage = -1;
    int sel = state.selectedImageMessage;
    if (sel < 0) {
        if (down & (LEFT_MASK | HidNpadButton_B)) { focusSidebar(state); state.repeatDirH = 0; return; }
        if ((down & RIGHT_MASK) && countImageMessages(state) > 0) {
            state.selectedImageMessage = adjacentImage(state, (int)state.messages.size(), -1);
            revealSelectedImage(state, true);
            return;
        }
    } else {
        if (down & HidNpadButton_B) { state.selectedImageMessage = -1; return; }
        if (n.up || n.right) {
            int older = adjacentImage(state, sel, -1);
            if (older >= 0) { state.selectedImageMessage = older; revealSelectedImage(state, true); }
        } else if (n.dn || n.left) {
            state.selectedImageMessage = adjacentImage(state, sel, 1);   // -1 past the newest: the field
            if (state.selectedImageMessage >= 0) revealSelectedImage(state, true);
            state.repeatDirH = 0;
        }
    }

    if (down & HidNpadButton_A) {
        if (state.selectedImageMessage >= 0)
            openViewer(state, state.messages[state.selectedImageMessage].imagePath, Screen::Chat, "");
        else
            writeMessage(state);
    } else if (down & HidNpadButton_Y) {
        retryLast(state);
    } else if ((down & HidNpadButton_L) && idle) {
        state.screenshotEntries = getAlbumImagesList();
        state.screenshotSelection = 0;
        state.scrView = GridView{};
        state.screen = Screen::Screenshots;
    }

    // Dictation: hold R to record, release to send (auto-stop at the cap).
    if ((down & HidNpadButton_R) && idle) {
        if (state.micAvailable) {
            audioStartCapture();
            state.recording = true;
            state.recordingStart = SDL_GetTicks();
        } else {
            showToast(state, uiText(state.config, "mic_no_device"));
        }
    }

    if (state.selectedImageMessage < 0) {   // no image focused: up/down scroll the chat
        int speed = (held & (HidNpadButton_ZL | HidNpadButton_ZR)) ? 120 : 32;
        if (held & (UP_MASK | DOWN_MASK)) { state.scrollVelocity = 0; state.scrollAnimTarget = -1; }
        if (held & UP_MASK)   state.scrollOffset = std::max(0, state.scrollOffset - speed);
        if (held & DOWN_MASK) state.scrollOffset += speed;
    }
}

static bool handleOptions(AppState& state, const Nav& n) {
    if (n.up && state.menuSelection > 0)            state.menuSelection--;
    if (n.dn && state.menuSelection < optCount - 1) state.menuSelection++;
    if (n.down & (HidNpadButton_B | HidNpadButton_Plus)) { state.screen = Screen::Chat; return true; }
    if (!(n.down & HidNpadButton_A)) return true;
    switch (state.menuSelection) {
    case 0: openModelPicker(state); break;
    case 1: openLanguagePicker(state); break;
    case 2: {
        const std::string& t = state.config.theme;
        state.config.theme = t == "system" ? "light" : (t == "light" ? "dark" : "system");
        saveConfig(state.config);
        applyTheme(state);
        break;
    }
    case 3: state.noticeFromAbout = true; state.screen = Screen::Notice; break;
    case 4:
        buildGalleryList(state);
        state.gallerySelection = 0; state.galView = GridView{};
        state.screen = Screen::Gallery;
        break;
    default: return false;   // Quit
    }
    return true;
}

static void closePicker(AppState& state) {
    state.screen = state.pickerReturn;
    if (state.pickerReturn == Screen::Chat) state.sidebarActive = true;
}

static void handlePicker(AppState& state, const Nav& n) {
    int rows = uiPickerRowCount(state);
    if (n.up)
        for (int i = state.pickerSel - 1; i >= 0; --i) if (uiPickerRowSelectable(state, i)) { state.pickerSel = i; break; }
    if (n.dn)
        for (int i = state.pickerSel + 1; i < rows; ++i) if (uiPickerRowSelectable(state, i)) { state.pickerSel = i; break; }
    if (n.up || n.dn) keepPickerSelectionVisible(state);
    if (n.down & HidNpadButton_B) { closePicker(state); return; }
    if (!(n.down & HidNpadButton_A) || !uiPickerRowSelectable(state, state.pickerSel)) return;

    if (state.screen == Screen::Models) {
        std::string name;
        if (state.pickerSel == 0) { state.config.model = MODEL_AUTO; name = uiText(state.config, "model_auto"); }
        else {
            const ModelInfo& m = state.pickerModels[state.pickerSel - 1];
            state.config.model = m.id; name = m.name;
        }
        saveConfig(state.config);
        showToast(state, uiText(state.config, "model_selected") + name);
        closePicker(state);
    } else if (state.screen == Screen::Languages) {
        state.config.language = LANGUAGES[state.pickerSel].code;
        saveConfig(state.config);
        showToast(state, uiText(state.config, "lang_selected") + std::string(LANGUAGES[state.pickerSel].name));
        closePicker(state);
    } else {   // conversation menu
        int i = conversationIndex(state, state.menuConvId);
        if (i < 0) { closePicker(state); return; }   // deleted meanwhile
        if (state.pickerSel == 0) {
            closePicker(state);
            std::string title;
            if (openTitleKeyboard(state.config, state.conversations[i].title, title) && !title.empty()
                && (i = conversationIndex(state, state.menuConvId)) >= 0) {
                Conversation& target = state.conversations[i];
                target.title = utf8Truncate(title, 80);
                target.updated = nowText();
                if (target.id == state.conversationId) state.conversationTitle = target.title;
                saveConversations(state.conversations);
            }
        } else {
            state.screen = Screen::ConfirmDelete;
            state.dialogSelection = 0;   // Cancel first: deleting takes a deliberate move
        }
    }
}

static void handleConfirmDelete(AppState& state, const Nav& n) {
    if (n.left)  state.dialogSelection = 0;
    if (n.right) state.dialogSelection = 1;
    if (n.down & HidNpadButton_B) { state.screen = Screen::Chat; state.sidebarActive = true; return; }
    if (n.down & HidNpadButton_A) {
        if (state.dialogSelection == 1) deleteConversation(state, state.menuConvId);
        state.screen = Screen::Chat;
        state.sidebarActive = true;
    }
}

static void handleScreenshots(AppState& state, const Nav& n) {
    int total = (int)state.screenshotEntries.size();
    gridNav(n, total, state.screenshotSelection);
    if (n.down & HidNpadButton_B) { state.screen = Screen::Chat; return; }
    if (total == 0 || state.screenshotSelection < 0 || state.screenshotSelection >= total) return;
    if (n.down & HidNpadButton_Y) {
        std::string image = loadAlbumImage(state.screenshotEntries[state.screenshotSelection]);
        if (!image.empty()) openViewer(state, image, Screen::Screenshots, image);
        else showToast(state, uiText(state.config, "no_capture"));
    } else if (n.down & HidNpadButton_A) {
        std::string image = loadAlbumImage(state.screenshotEntries[state.screenshotSelection]);
        if (image.empty()) { showToast(state, uiText(state.config, "no_capture")); return; }
        requestThumbnail(image);        // it will be in the gallery: thumbnail it now
        analyzeCapture(state, image);   // keyboard -> send (Chat), or cancel -> stay here
    }
}

static void handleGallery(AppState& state, const Nav& n) {
    int total = (int)state.galleryImages.size();
    gridNav(n, total, state.gallerySelection);
    if (n.down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 4; return; }
    if (total == 0 || state.gallerySelection < 0 || state.gallerySelection >= total) return;
    const GalleryImage& gi = state.galleryImages[state.gallerySelection];
    if (n.down & HidNpadButton_Y)      openViewer(state, gi.path, Screen::Gallery, "");
    else if (n.down & HidNpadButton_A) goToImageConversation(state, gi);
}

static void closeViewer(AppState& state) {
    state.screen = state.imageViewerReturn;
    if (!state.imageViewerTemp.empty()) {   // album preview copy: don't leave it behind
        remove(state.imageViewerTemp.c_str());
        forgetImage(state.imageViewerTemp);   // each copy has its own name: its texture is never reused
        state.imageViewerTemp.clear();
    }
    state.imageViewerReturn = Screen::Chat;
}

static void handleViewer(AppState& state, const Nav& n) {
    if (n.down || (n.held & (HidNpadButton_ZL | HidNpadButton_ZR | UP_MASK | DOWN_MASK | LEFT_MASK | RIGHT_MASK)))
        state.viewerActiveAt = SDL_GetTicks();
    bool shot = state.imageViewerReturn == Screen::Screenshots;
    bool gal  = state.imageViewerReturn == Screen::Gallery;
    if (n.held & HidNpadButton_ZR) state.viewerZoom *= 1.04f;
    if (n.held & HidNpadButton_ZL) state.viewerZoom /= 1.04f;
    state.viewerZoom = std::max(1.0f, std::min(state.viewerZoom, 4.0f));
    bool zoomed = state.viewerZoom > 1.01f;
    if (!zoomed) { state.viewerPanX = 0.0f; state.viewerPanY = 0.0f; }
    if (zoomed) {   // the stick pans the picture; the renderer clamps it to the edges
        const float sp = 16.0f;
        if (n.held & LEFT_MASK)  state.viewerPanX += sp;
        if (n.held & RIGHT_MASK) state.viewerPanX -= sp;
        if (n.held & UP_MASK)    state.viewerPanY += sp;
        if (n.held & DOWN_MASK)  state.viewerPanY -= sp;
    } else if (n.left || n.right) {
        int dir = n.right ? 1 : -1;
        if (shot) {
            int ns = state.screenshotSelection + dir;
            if (ns >= 0 && ns < (int)state.screenshotEntries.size()) {
                std::string img = loadAlbumImage(state.screenshotEntries[ns]);
                if (!img.empty()) {
                    state.screenshotSelection = ns;
                    if (!state.imageViewerTemp.empty()) {
                        remove(state.imageViewerTemp.c_str());
                        forgetImage(state.imageViewerTemp);
                    }
                    state.imageViewerTemp = img;
                    state.imageViewerPath = img;
                }
            }
        } else if (gal) {
            int ns = state.gallerySelection + dir;
            if (ns >= 0 && ns < (int)state.galleryImages.size()) {
                state.gallerySelection = ns;
                state.imageViewerPath = state.galleryImages[ns].path;
            }
        } else {
            int ni = stepImageMessage(state, state.selectedImageMessage, dir);
            if (ni >= 0) { state.selectedImageMessage = ni; state.imageViewerPath = state.messages[ni].imagePath; }
        }
    }
    if (shot && (n.down & HidNpadButton_A)) {
        // Analyse this capture: the preview copy becomes the message image.
        std::string image = state.imageViewerTemp;
        state.imageViewerTemp.clear();
        state.imageViewerReturn = Screen::Chat;
        if (!analyzeCapture(state, image)) state.screen = Screen::Screenshots;
    } else if (gal && (n.down & HidNpadButton_A) && state.gallerySelection < (int)state.galleryImages.size()) {
        state.imageViewerReturn = Screen::Chat;
        goToImageConversation(state, state.galleryImages[state.gallerySelection]);
    } else if (n.down & (HidNpadButton_B | HidNpadButton_A)) {
        closeViewer(state);
        if (state.screen == Screen::Chat) revealSelectedImage(state, false);
    }
}

// ---- Async results ----------------------------------------------------------------

static void pollChatResult(AppState& state) {
    std::lock_guard<std::mutex> lock(state.resultMutex);
    if (!state.resultReady) return;
    // The conversation that asked, even if the user moved on; it may also
    // have been deleted meanwhile, and then nothing is kept.
    const std::string convId = state.resultConvId;
    bool sameConv = convId.empty() || convId == state.conversationId;
    bool targetExists = sameConv || conversationIndex(state, convId) >= 0;
    if (!targetExists) state.resultImageBytes.clear();
    // A picture comes back as bytes; the file is written here, on the main
    // thread (the SD card is not safe to use from a worker).
    bool hadImageBytes = !state.resultImageBytes.empty();
    std::string imgPath;
    if (hadImageBytes) {
        imgPath = saveGeneratedImage(state.resultImageBytes);
        state.resultImageBytes.clear();
    }
    bool isImage = !imgPath.empty();
    if (isImage) requestThumbnail(imgPath);
    bool saveFailed = hadImageBytes && !isImage;   // the service drew it; the SD card refused it
    bool isError = state.resultError || saveFailed;
    Message reply = isImage
        ? Message{"assistant", "", nowText(), imgPath}
        : Message{isError ? "error" : "assistant",
                  saveFailed ? std::string(uiText(state.config, "image_save_failed"))
                  : isError  ? netErrorText(state.config, state.resultErrorCode,
                                            state.resultApiDetail, state.resultWaitSeconds)
                             : state.resultText,
                  nowText(), ""};
    // The model the user picked stopped being free; the worker already
    // answered through the free router. Make that the setting too, unless the
    // user has picked another model since.
    if (state.resultModelReset && state.config.model == state.resultModel) {
        state.config.model = MODEL_AUTO;
        saveConfig(state.config);
        showToast(state, uiText(state.config, "model_not_free"));
    }
    state.resultModelReset = false;
    if (sameConv) {
        state.messages.push_back(reply);
        state.messages.back().born = SDL_GetTicks();
        state.scrollOffset = 1000000; state.scrollVelocity = 0; state.scrollAnimTarget = -1;
        std::string focused = focusedConversationId(state);
        storeCurrentConversation(state);
        refocusConversation(state, focused);
    } else {
        deliverToConversation(state, convId, reply);
    }
    state.resultReady = false;
}

static void pollCatalog(AppState& state) {
    bool fetched = false;
    ModelCatalog fresh;
    {
        std::lock_guard<std::mutex> lock(state.catalogMutex);
        if (!state.catalogReady) return;
        state.catalogReady = false;
        fetched = state.catalogOk;
        fresh = std::move(state.catalogFetched);
    }
    if (!fetched) return;
    state.catalogFresh = true;
    state.catalog = std::move(fresh);
    // An empty answer is real (no free model today) but must not erase the
    // last useful cache.
    if (!state.catalog.models.empty()) saveModelCache(state.catalog);
    if (resetUnknownModel(state.config, catalogFreeIds(state.catalog))) {
        saveConfig(state.config);
        showToast(state, uiText(state.config, "model_not_free"));
    }
    // The picker is open: show the new list, the selection on the same row.
    if (state.screen == Screen::Models) {
        std::string selected = state.pickerSel > 0 && state.pickerSel <= (int)state.pickerModels.size()
            ? state.pickerModels[state.pickerSel - 1].id : std::string(MODEL_AUTO);
        buildModelRows(state, selected);
    }
}

static void pollTranscription(AppState& state) {
    std::lock_guard<std::mutex> lock(state.sttMutex);
    if (!state.sttResultReady) return;
    // A dictated message starts a request: it waits until the one running (if
    // any) has answered, rather than being sent with nothing to carry it.
    bool sends = !state.sttResultError && !state.sttResultText.empty() && !state.sttDropped;
    if (sends && state.busy.load()) return;
    state.sttResultReady = false;
    if (state.sttDropped) { state.sttDropped = false; return; }   // its conversation was deleted
    if (state.sttResultError || state.sttResultText.empty()) {
        // The free service allows 2 dictations a minute: say so, rather than
        // a generic failure the user would retry at once.
        showToast(state, uiText(state.config,
            state.sttErrorCode == NetError::RateLimited ? "stt_rate" : "mic_error"));
        return;
    }
    // Send to the conversation the user was in when they SPOKE.
    std::string input = state.sttResultText;
    bool switchedAway = !state.sttConvId.empty() && state.sttConvId != state.conversationId;
    if (!switchedAway) {
        std::string focused = focusedConversationId(state);
        sendUserMessage(state, input);
        refocusConversation(state, focused);
        return;
    }
    Message userMsg{"user", input, nowText()};
    bool exists = std::any_of(state.conversations.begin(), state.conversations.end(),
                              [&](const Conversation& c) { return c.id == state.sttConvId; });
    if (exists) {
        deliverToConversation(state, state.sttConvId, userMsg);
    } else {
        // It was a brand-new empty chat, discarded on the switch: recreate it.
        Conversation c{state.sttConvId, titleFromText(input), state.sttConvCreated, nowText(), {userMsg}};
        state.conversations.insert(state.conversations.begin(), c);
        saveConversations(state.conversations);
        // Everything moved down one row: keep the selection on the same one.
        state.conversationSelection = std::min(state.conversationSelection + 1,
                                               (int)state.conversations.size() - 1);
    }
    startSmartRequestFor(state, state.sttConvId);
}

// ---- Frame --------------------------------------------------------------------------

void appStart(AppState& state) {
    applyTheme(state);
    state.screen = state.config.noticeAccepted ? Screen::Chat : Screen::Notice;
    state.micAvailable = audioHasDevice();
    // Last launch's model list right away; the current one from the network
    // in the background, once the notice has been accepted.
    state.catalog = loadModelCache();
    if (state.config.noticeAccepted) startCatalogFetch(state);
}

bool appFrame(AppState& state, const Fonts& fonts, u64 down, u64 held) {
    (void)fonts;
    bool running = true;

    if (state.revealImageNextFrame) { state.revealImageNextFrame = false; revealSelectedImage(state, false); }

    // Hot-plugged USB microphone, polled only while none is known: listing
    // inputs while capturing is unreliable.
    if (!state.micAvailable && !state.recording && !state.sttBusy.load() && SDL_GetTicks() >= state.micCheckAt) {
        state.micAvailable = audioHasDevice();
        state.micCheckAt   = SDL_GetTicks() + 1500;
    }

    pollTouch(state, down);

    Nav n;
    n.down = down; n.held = held;
    if (!(held & (UP_MASK | DOWN_MASK)))    state.repeatDirV = 0;
    if (!(held & (LEFT_MASK | RIGHT_MASK))) state.repeatDirH = 0;
    n.up    = repeatAxis(down, held, UP_MASK,   -1, state.repeatDirV, state.repeatAtV);
    n.dn    = repeatAxis(down, held, DOWN_MASK,  1, state.repeatDirV, state.repeatAtV);
    n.left  = repeatAxis(down, held, LEFT_MASK, -1, state.repeatDirH, state.repeatAtH);
    n.right = repeatAxis(down, held, RIGHT_MASK, 1, state.repeatDirH, state.repeatAtH);

    switch (state.screen) {
    case Screen::Notice:           running = handleNotice(state, n); break;
    case Screen::Chat:             handleChat(state, n); break;
    case Screen::Options:          running = handleOptions(state, n); break;
    case Screen::Models:
    case Screen::Languages:
    case Screen::ConversationMenu: handlePicker(state, n); break;
    case Screen::ConfirmDelete:    handleConfirmDelete(state, n); break;
    case Screen::Screenshots:      handleScreenshots(state, n); break;
    case Screen::Gallery:          handleGallery(state, n); break;
    case Screen::ImageViewer:      handleViewer(state, n); break;
    }
    // A recording only lives on the chat screen.
    if (state.recording && state.screen != Screen::Chat) stopRecording(state, false);

    // Eased scroll toward a revealed image, then inertia after a flick.
    if (state.scrollAnimTarget >= 0 && state.screen == Screen::Chat) {
        int tgt  = std::min(state.scrollAnimTarget, std::max(0, state.chatMaxScroll));
        int diff = tgt - state.scrollOffset;
        if (diff > -2 && diff < 2) { state.scrollOffset = tgt; state.scrollAnimTarget = -1; }
        else state.scrollOffset += (int)(diff * 0.30f) + (diff > 0 ? 1 : -1);
    }
    if (state.screen == Screen::Chat && !state.touchActive && std::fabs(state.scrollVelocity) > 0.5f) {
        state.scrollResidue += state.scrollVelocity;
        int step = (int)state.scrollResidue;
        state.scrollOffset += step;
        state.scrollResidue -= step;
        state.scrollVelocity *= 0.92f;
        if (state.scrollOffset <= 0 || state.scrollOffset >= state.chatMaxScroll) {
            state.scrollOffset = std::max(0, std::min(state.scrollOffset, state.chatMaxScroll));
            state.scrollVelocity = 0; state.scrollResidue = 0;
        }
    }

    pollChatResult(state);
    pollCatalog(state);
    pollTranscription(state);

    // The conversation list follows the selection only when it moves, so a
    // finger can scroll it freely.
    int maxFirst = std::max(0, (int)state.conversations.size() - sideVisible);
    if (state.conversationSelection != state.lastConvSel) {
        if (state.conversationSelection < state.sidebarFirstIndex)
            state.sidebarFirstIndex = state.conversationSelection;
        else if (state.conversationSelection >= state.sidebarFirstIndex + sideVisible)
            state.sidebarFirstIndex = state.conversationSelection - sideVisible + 1;
        state.lastConvSel = state.conversationSelection;
    }
    state.sidebarFirstIndex = std::max(0, std::min(state.sidebarFirstIndex, maxFirst));

    if (state.screen == Screen::Screenshots)
        animateGrid((int)state.screenshotEntries.size(), state.screenshotSelection, state.scrView);
    else if (state.screen == Screen::Gallery)
        animateGrid((int)state.galleryImages.size(), state.gallerySelection, state.galView);

    return running;
}

void appStop(AppState& state) {
    if (state.recording) stopRecording(state, false);
    // Every detached worker holds &state and uses curl: wait for them all
    // before `state` and curl go away. Cancelled, their transfers end at once;
    // what they bring back is still delivered (an interrupted answer as an
    // error, which Retry can redo next time).
    netCancelAll();
    for (;;) {
        pollChatResult(state);
        pollTranscription(state);   // a dictation held for the running answer: sent now, cancelled at once
        // sttBusy before sttResultReady: the worker sets the result, then clears sttBusy.
        bool working = state.busy.load() || state.sttBusy.load() || state.catalogBusy.load();
        bool sttPending;
        {
            std::lock_guard<std::mutex> lock(state.sttMutex);
            sttPending = state.sttResultReady;
        }
        if (!working && !sttPending) break;
        SDL_Delay(20);
    }
    pollChatResult(state);
    storeCurrentConversation(state);
    // An album preview copy open in the viewer: not a message image, so
    // nothing else would ever delete it.
    if (!state.imageViewerTemp.empty()) remove(state.imageViewerTemp.c_str());
}
