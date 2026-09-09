// SDL2 stub — native test builds only. types.h needs exactly these three names.
#pragma once
#include <cstdint>
typedef uint32_t Uint32;
typedef struct { unsigned char r, g, b, a; } SDL_Color;
static inline Uint32 SDL_GetTicks() { return 0; }
