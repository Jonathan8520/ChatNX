#pragma once
#include <SDL2/SDL.h>

// ============================================================================
//  DESIGN SYSTEM — Cyber-Dark palette + layout geometry.
//
//  Geometry lives HERE and nowhere else: rendering (ui.cpp) and touch
//  hit-testing (main.cpp) read the same constants. No more magic numbers
//  copied by hand between what is drawn and what is tapped.
// ============================================================================

namespace Theme {
    // Backgrounds
    inline constexpr SDL_Color bgDeep      = {11, 14, 23, 255};
    inline constexpr SDL_Color bgSidebar   = {18, 22, 35, 255};
    inline constexpr SDL_Color bgCard      = {26, 32, 50, 255};
    inline constexpr SDL_Color bgElevated  = {35, 43, 67, 255};
    inline constexpr SDL_Color bgHover     = {48, 59, 90, 255};

    // Accents
    inline constexpr SDL_Color accentCyan   = {0, 240, 255, 255};
    inline constexpr SDL_Color accentPurple = {147, 51, 234, 255};
    inline constexpr SDL_Color accentMuted  = {45, 55, 85, 255};

    // Text
    inline constexpr SDL_Color textPrimary   = {243, 244, 246, 255};
    inline constexpr SDL_Color textSecondary = {156, 163, 175, 255};
    inline constexpr SDL_Color textMuted     = {107, 114, 128, 255};
    inline constexpr SDL_Color textAccent    = {165, 243, 252, 255};

    // Semantic
    inline constexpr SDL_Color success = {16, 185, 129, 255};
    inline constexpr SDL_Color warning = {245, 158, 11, 255};
    inline constexpr SDL_Color error   = {239, 68, 68, 255};
    inline constexpr SDL_Color errorBg = {69, 26, 26, 255};

    // Chat bubbles
    inline constexpr SDL_Color bubbleUser   = {59, 130, 246, 255};
    inline constexpr SDL_Color bubbleAssist = {31, 41, 55, 255};

    // Scrollbar
    inline constexpr SDL_Color scrollTrack = {25, 25, 40, 255};
    inline constexpr SDL_Color scrollThumb = {80, 70, 180, 200};
    inline constexpr int scrollW = 6;

    // Physical Switch buttons
    inline constexpr SDL_Color btnA      = {239, 68, 68, 255};
    inline constexpr SDL_Color btnB      = {245, 158, 11, 255};
    inline constexpr SDL_Color btnX      = {59, 130, 246, 255};
    inline constexpr SDL_Color btnY      = {16, 185, 129, 255};
    inline constexpr SDL_Color btnSystem = {107, 114, 128, 255};

    // Global dimensions
    inline constexpr int screenW  = 1280;
    inline constexpr int screenH  = 720;
    inline constexpr int sidebarW = 320;
    inline constexpr int headerH  = 70;
    inline constexpr int inputH   = 80;
    inline constexpr int borderR  = 10;
}

// Geometry shared between drawing and touch hit-testing.
namespace Layout {
    // Sidebar: model selector (below the header divider at Theme::headerH)
    inline constexpr int modelBtnY = 100;
    inline constexpr int modelBtnH = 48;

    // Sidebar: conversation list
    inline constexpr int convListY   = 180;  // Y of the first row
    inline constexpr int convRowH    = 58;   // vertical step between rows
    inline constexpr int convCardH   = 52;   // height of one card
    inline constexpr int convVisible = 7;    // rows visible at once

    // Sidebar: bottom action bar (top edge aligned with the main input bar at
    // Theme::screenH - Theme::inputH, so the two footer dividers form one line)
    inline constexpr int bottomBarY = 640;
    inline constexpr int bottomBtnY = 656;
    inline constexpr int bottomBtnH = 48;
    inline constexpr int bottomBtnW = 135;

    // Options screen
    inline constexpr int optBaseY = 100;
    inline constexpr int optCardH = 56;
    inline constexpr int optGap   = 14;
    inline constexpr int optStep  = optCardH + optGap;  // 70
    inline constexpr int optCount = 6;

    // Models screen
    inline constexpr int modBaseY = 100;
    inline constexpr int modRowH  = 50;
    inline constexpr int modStep  = 60;

    // Languages screen
    inline constexpr int langBaseY   = 100;
    inline constexpr int langRowH    = 50;
    inline constexpr int langStep    = 58;
    inline constexpr int langVisible = 9;   // rows shown at once (fills the space above the control bar)

    // Screenshots screen
    inline constexpr int scrBaseY   = 100;
    inline constexpr int scrRowH    = 50;
    inline constexpr int scrStep    = 58;
    inline constexpr int scrVisible = 8;

    // Confirmation dialog
    inline constexpr int dlgW = 540;
    inline constexpr int dlgH = 290;
}
