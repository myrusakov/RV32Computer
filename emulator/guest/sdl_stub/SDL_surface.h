#ifndef RV32_SDL_SURFACE_H
#define RV32_SDL_SURFACE_H

#include "SDL_pixels.h"

typedef struct SDL_Surface
{
    Uint32 flags;
    SDL_PixelFormat* format;
    int w;
    int h;
    int pitch;
    void* pixels;
} SDL_Surface;

#define SDL_MUSTLOCK(surface) 0

#ifdef __cplusplus
extern "C"
{
#endif
    SDL_Surface* SDL_CreateRGBSurface(Uint32 flags, int width, int height, int depth, Uint32 redMask, Uint32 greenMask,
                                      Uint32 blueMask, Uint32 alphaMask);
    SDL_Surface* SDL_ConvertSurface(SDL_Surface* source, const SDL_PixelFormat* format, Uint32 flags);
    SDL_Surface* SDL_LoadBMP(const char* path);
    int SDL_SaveBMP(SDL_Surface* surface, const char* path);
    void SDL_FreeSurface(SDL_Surface* surface);
#ifdef __cplusplus
}
#endif

#endif
