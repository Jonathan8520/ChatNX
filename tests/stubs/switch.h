// ============================================================================
//  libnx stub — native (host) test builds only.
//
//  The modules under test (util, json, store, i18n) are portable C++, but they
//  include types.h, which includes <switch.h>. Rather than carve the code up to
//  suit the tests, this supplies the handful of names those headers actually
//  need. Every Set* call reports failure on purpose: that drives
//  detectSystemLanguage() down its documented "unmapped or failing -> en" path,
//  which is itself worth asserting.
//
//  This file is NEVER part of the Switch build (the Makefile compiles `source`
//  only, and devkitPro's real <switch.h> wins there).
// ============================================================================
#pragma once
#include <cstdint>
#include <ctime>

typedef uint32_t Result;
typedef uint64_t u64;
typedef int32_t  SetLanguage;

static inline Result setInitialize() { return 1; }
static inline void   setExit() {}
static inline Result setGetSystemLanguage(u64* out) { (void)out; return 1; }
static inline Result setMakeLanguage(u64 code, SetLanguage* out) { (void)code; (void)out; return 1; }

#define R_FAILED(r)    ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)

// MSVCRT swaps the argument order of the reentrant localtime. POSIX hosts have
// the real localtime_r and must keep it.
#ifdef _WIN32
#define localtime_r(t, tm) localtime_s((tm), (t))
#endif

// Language ids: only their existence and distinctness matter here.
// The 18 ids libnx exposes, in its own order. If util.cpp starts handling a new
// one, add it here too or the host build stops compiling.
enum {
    SetLanguage_JA = 0, SetLanguage_ENUS, SetLanguage_FR,   SetLanguage_DE,
    SetLanguage_IT,     SetLanguage_ES,   SetLanguage_ZHCN, SetLanguage_KO,
    SetLanguage_NL,     SetLanguage_PT,   SetLanguage_RU,   SetLanguage_ZHTW,
    SetLanguage_ENGB,   SetLanguage_FRCA, SetLanguage_ES419,
    SetLanguage_ZHHANS, SetLanguage_ZHHANT, SetLanguage_PTBR,
};

// types.h holds one album-service field; nothing native touches it.
typedef struct { uint64_t size; uint8_t data[32]; } CapsAlbumEntry;
