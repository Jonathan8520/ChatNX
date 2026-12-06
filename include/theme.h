#pragma once
#include <SDL2/SDL.h>

// ============================================================================
//  DESIGN SYSTEM — the console's own look (System Settings), in its two themes.
//
//  Colours: one Palette per theme; `P` points at the one in use and every
//  drawing call reads it, so switching theme is a pointer swap.
//  Geometry: Layout, shared by drawing (ui.cpp) and input (app.cpp). One
//  corner radius, a few spacing steps, nothing measured by hand twice.
// ============================================================================

struct Palette {
    SDL_Color bg;               // screen background
    SDL_Color sidebar;          // conversation list
    SDL_Color text;
    SDL_Color textSecondary;    // sub-labels, time separators, placeholders
    SDL_Color rule;             // header and footer lines
    SDL_Color separator;        // between rows
    SDL_Color accent;           // "current or selected", nothing else
    SDL_Color value;            // a setting's value, the check mark
    SDL_Color valueFaint;       // a value that cannot be chosen
    SDL_Color focusFill;        // inside the focus ring
    SDL_Color focus1, focus2;   // the ring pulses between these
    SDL_Color userBubble;
    SDL_Color field;            // the compose field, buttons on a page
    SDL_Color fieldBorder;      // light theme only (alpha 0 in dark)
    SDL_Color dialog;           // dialogs and pickers
    SDL_Color dialogButton;     // dialog button labels
    SDL_Color dialogSeparator;
    SDL_Color error;
    SDL_Color scrollbar;
    SDL_Color progressTrack;
    bool      dark;
};

inline constexpr Palette kDark = {
    {0x2D, 0x2D, 0x2D, 255}, {0x32, 0x32, 0x32, 255}, {0xFF, 0xFF, 0xFF, 255}, {0xA3, 0xA3, 0xA3, 255},
    {0xFF, 0xFF, 0xFF, 255}, {0x4E, 0x4E, 0x4E, 255}, {0x00, 0xFF, 0xCC, 255}, {0x58, 0xC3, 0xA9, 255},
    {0x5D, 0x67, 0x69, 255}, {0x1F, 0x22, 0x27, 255}, {0x19, 0x8A, 0xC6, 255}, {0x89, 0xF1, 0xF2, 255},
    {0x46, 0x46, 0x46, 255}, {0x20, 0x20, 0x20, 255}, {0x00, 0x00, 0x00, 0},   {0x46, 0x46, 0x46, 255},
    {0x03, 0xFB, 0xC7, 255}, {0x67, 0x67, 0x67, 255}, {0xFA, 0x5A, 0x3A, 255}, {0x70, 0x70, 0x70, 255},
    {0x46, 0x46, 0x46, 255}, true,
};

inline constexpr Palette kLight = {
    {0xEB, 0xEB, 0xEB, 255}, {0xF0, 0xF0, 0xF0, 255}, {0x2D, 0x2D, 0x2D, 255}, {0x69, 0x69, 0x69, 255},
    {0x2D, 0x2D, 0x2D, 255}, {0xCF, 0xCF, 0xCF, 255}, {0x31, 0x4F, 0xEB, 255}, {0x2B, 0x51, 0xE2, 255},
    {0xB5, 0xB8, 0xBF, 255}, {0xFC, 0xFF, 0xF8, 255}, {0x0D, 0xB6, 0xD5, 255}, {0x50, 0xEF, 0xD9, 255},
    {0xFF, 0xFF, 0xFF, 255}, {0xFF, 0xFF, 0xFF, 255}, {0xDF, 0xDF, 0xDF, 255}, {0xF0, 0xF0, 0xF0, 255},
    {0x2E, 0x4E, 0xFF, 255}, {0xD2, 0xD2, 0xD2, 255}, {0xBF, 0x34, 0x18, 255}, {0xB0, 0xB0, 0xB0, 255},
    {0xCF, 0xCF, 0xCF, 255}, false,
};

// The palette in use (gfx.cpp). Main thread only, like all drawing.
extern const Palette* P;
// Returns true if the palette actually changed.
bool setPaletteDark(bool dark);

namespace Layout {
    inline constexpr int screenW = 1280;
    inline constexpr int screenH = 720;
    inline constexpr int radius  = 5;      // the one corner radius

    // Header: title at x=75 (28 px), optional subtitle right-aligned to 1220,
    // a 1 px rule at the bottom.
    inline constexpr int headerH     = 88;
    inline constexpr int headerTextY = 26;
    inline constexpr int marginL     = 75;
    inline constexpr int marginR     = 1220;
    inline constexpr int ruleL       = 30;
    inline constexpr int ruleR       = 1250;

    // Footer: a rule at y=647, button hints right-aligned to 1220, a status
    // line (16 px) at the left.
    inline constexpr int footerY   = 647;
    inline constexpr int footerMid = 683;

    // Sidebar (conversation list). Row 0 is "New conversation", then a
    // separator, then the conversations.
    inline constexpr int sideW       = 410;
    inline constexpr int sideRowX    = 30;
    inline constexpr int sideRowW    = 350;
    inline constexpr int sideTextX   = 65;
    inline constexpr int sideNewY    = 103;
    inline constexpr int sideSepY    = 188;
    inline constexpr int sideListY   = 203;
    inline constexpr int rowH        = 70;
    inline constexpr int sideVisible = 6;

    // Chat pane: always 750 px wide (a comfortable reading width), to the
    // right of the sidebar, or centred when the sidebar is hidden.
    inline constexpr int paneW        = 750;
    inline constexpr int paneXSidebar = 470;
    inline constexpr int paneXAlone   = (screenW - paneW) / 2;   // 265
    inline constexpr int chatTop      = 98;
    inline constexpr int composeY     = 572;
    inline constexpr int composeH     = 60;
    inline constexpr int chatBottom   = composeY - 10;
    inline constexpr int bubbleMaxW   = 560;

    // Options page: full width rows.
    inline constexpr int optX      = 60;
    inline constexpr int optW      = 1160;
    inline constexpr int optY      = 118;
    inline constexpr int optCount  = 6;

    // Picker (model, language, conversation menu): a centred panel.
    inline constexpr int pickW       = 720;
    inline constexpr int pickX       = (screenW - pickW) / 2;
    inline constexpr int pickTitleH  = 71;
    inline constexpr int pickRowH    = 60;
    inline constexpr int pickAutoH   = 90;      // the "Auto" row carries a sub-label
    inline constexpr int pickMaxH    = 540;

    // Dialog.
    inline constexpr int dlgW    = 770;
    inline constexpr int dlgBtnH = 72;

    // Image grids (screenshots, gallery): 4 columns of 16:9 tiles.
    inline constexpr int gridCols  = 4;
    inline constexpr int tileW     = 272;
    inline constexpr int tileH     = 153;
    inline constexpr int gridGap   = 24;
    inline constexpr int gridX     = 60;
    inline constexpr int gridTop   = 118;
    inline constexpr int gridStep  = tileH + gridGap;   // 177
    inline constexpr int gridViewY = 103;
    inline constexpr int gridViewH = footerY - 15 - gridViewY;   // 529

    // First-launch notice.
    inline constexpr int noticeX = 265;
    inline constexpr int noticeW = 750;
    inline constexpr int noticeY = 148;
}
