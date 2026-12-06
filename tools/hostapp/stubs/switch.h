// ============================================================================
//  libnx stand-in for the desktop build (tools/hostapp). Only the names the
//  portable modules use: integer types, result macros, the controller button
//  masks (same values as libnx), the album structures, and service calls that
//  report failure so every caller takes its "service unavailable" path.
//  NEVER part of the Switch build: the Makefile compiles `source` only, and
//  devkitPro's real <switch.h> wins there.
// ============================================================================
#pragma once
#include <cstdint>
#include <ctime>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t  s32;
typedef uint32_t Result;

#define R_FAILED(r)    ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define BITL(n)        (1ULL << (n))

static constexpr u64 HidNpadButton_A = BITL(0),  HidNpadButton_B = BITL(1),
    HidNpadButton_X = BITL(2),  HidNpadButton_Y = BITL(3),  HidNpadButton_StickL = BITL(4),
    HidNpadButton_StickR = BITL(5), HidNpadButton_L = BITL(6), HidNpadButton_R = BITL(7),
    HidNpadButton_ZL = BITL(8), HidNpadButton_ZR = BITL(9), HidNpadButton_Plus = BITL(10),
    HidNpadButton_Minus = BITL(11), HidNpadButton_Left = BITL(12), HidNpadButton_Up = BITL(13),
    HidNpadButton_Right = BITL(14), HidNpadButton_Down = BITL(15),
    HidNpadButton_StickLLeft = BITL(16), HidNpadButton_StickLUp = BITL(17),
    HidNpadButton_StickLRight = BITL(18), HidNpadButton_StickLDown = BITL(19),
    HidNpadButton_StickRLeft = BITL(20), HidNpadButton_StickRUp = BITL(21),
    HidNpadButton_StickRRight = BITL(22), HidNpadButton_StickRDown = BITL(23);

// System language (util.cpp): fails, so detectSystemLanguage() says "en".
typedef int32_t SetLanguage;
static inline Result setInitialize() { return 1; }
static inline void   setExit() {}
static inline Result setGetSystemLanguage(u64* out) { (void)out; return 1; }
static inline Result setMakeLanguage(u64 code, SetLanguage* out) { (void)code; (void)out; return 1; }
enum {
    SetLanguage_JA = 0, SetLanguage_ENUS, SetLanguage_FR,   SetLanguage_DE,
    SetLanguage_IT,     SetLanguage_ES,   SetLanguage_ZHCN, SetLanguage_KO,
    SetLanguage_NL,     SetLanguage_PT,   SetLanguage_RU,   SetLanguage_ZHTW,
    SetLanguage_ENGB,   SetLanguage_FRCA, SetLanguage_ES419,
    SetLanguage_ZHHANS, SetLanguage_ZHHANT, SetLanguage_PTBR,
};

// Album (types.h, gfx.cpp): the desktop album is a plain folder.
typedef struct { u16 year; u8 month, day, hour, minute, second, id; } CapsAlbumFileDateTime;
typedef struct { u64 application_id; CapsAlbumFileDateTime datetime; u8 storage, content, unknown_12, unknown_13; u8 pad_x14[4]; } CapsAlbumFileId;
typedef struct { u64 size; CapsAlbumFileId file_id; } CapsAlbumEntry;
static inline Result capsaInitialize() { return 1; }
static inline void   capsaExit() {}
static inline Result capsaLoadAlbumFileThumbnail(const CapsAlbumFileId*, u64*, void*, u64) { return 1; }
