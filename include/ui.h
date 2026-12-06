#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "types.h"
#include "gfx.h"  // FontChain

// Font set: one chain per size. Each chain carries the Nintendo shared fonts
// (Latin/Japanese, Chinese Simplified/Traditional, Korean, and the button
// glyphs) plus the bundled Noto Sans faces (Arabic, Hebrew, Thai, Devanagari
// and the Latin gaps), and renders every string with per-glyph fallback.
struct Fonts {
    FontChain title;  // 28 px: page titles
    FontChain body;   // 22 px: text, rows, hints
    FontChain small;  // 16 px: sub-labels, time separators, toasts, status
};

// Draws the whole application for the current state (and records where
// everything tappable is: see uiHitTest).
void renderApp(SDL_Renderer* renderer, const Fonts& fonts, AppState& state);

// Queues a transient toast (top right, about 4 s).
void showToast(AppState& state, const std::string& text);

// ---- Touch -----------------------------------------------------------------
// Every frame, renderApp records the tappable things it drew, topmost last.
// Input looks them up there instead of recomputing the layout, so what is
// tapped is always what is on screen.
enum class Hit {
    None,
    Button,          // a footer hint: `index` is the HidNpadButton mask (low 32 bits)
    SidebarNew,      // "New conversation" row
    SidebarConv,     // a conversation row: index
    Compose,         // the compose field
    ChatImage,       // an image in the chat: message index
    ChatRetry,       // the retry action under a failed answer
    Option,          // an Options row: index
    PickerRow,       // a picker row: index
    PickerOutside,   // outside the picker panel (closes it)
    DialogButton,    // a dialog button: index
    Tile,            // an image grid tile: index
    NoticeButton,    // the notice's Continue/OK button
};
struct HitRegion { SDL_Rect rect; Hit kind; int index; };

// The topmost region under (x, y); kind None if there is none.
HitRegion uiHitTest(int x, int y);

// Which scrollable area a drag starting at (x, y) moves.
enum class ScrollArea { None, Chat, Sidebar, Picker, Grid };
ScrollArea uiScrollAreaAt(const AppState& state, int x, int y);

// Geometry the input code needs to keep a selection in view.
int  uiPickerVisibleRows(const AppState& state);   // rows the open picker shows at once
int  uiPickerMaxFirst(const AppState& state);      // the first row once scrolled to the end
int  uiPickerRowCount(const AppState& state);      // rows it has (selectable or not)
bool uiPickerRowSelectable(const AppState& state, int row);
// Pixel position (relative to the top of the chat content) and height of a
// message's image, for revealing it; false if it has none.
bool uiChatImageSpan(const AppState& state, int messageIndex, int& top, int& height);
int  uiChatViewHeight();
// Left edge of the chat pane (it moves when the sidebar is hidden).
int  uiPaneX(const AppState& state);
