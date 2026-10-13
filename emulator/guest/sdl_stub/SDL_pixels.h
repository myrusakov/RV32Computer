#ifndef RV32_SDL_PIXELS_H
#define RV32_SDL_PIXELS_H

#include "SDL_stdinc.h"

#define SDL_PIXELFORMAT_BGRA32 0x16862004U

typedef struct SDL_Color
{
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 a;
} SDL_Color;

typedef struct SDL_Palette SDL_Palette;

typedef struct SDL_PixelFormat
{
    Uint32 format;
    SDL_Palette* palette;
    Uint8 BitsPerPixel;
    Uint8 BytesPerPixel;
    Uint8 padding[2];
} SDL_PixelFormat;

#ifdef __cplusplus
extern "C"
{
#endif
    SDL_PixelFormat* SDL_AllocFormat(Uint32 pixelFormat);
    void SDL_FreeFormat(SDL_PixelFormat* format);
    int SDL_SetPaletteColors(SDL_Palette* palette, const SDL_Color* colors, int firstColor, int colorCount);
#ifdef __cplusplus
}
#endif

#endif
