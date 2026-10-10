#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)
#define DISPLAY_WIDTH (*(volatile const uint32_t*)0x10002000u)
#define DISPLAY_HEIGHT (*(volatile const uint32_t*)0x10002004u)
#define DISPLAY_STRIDE (*(volatile const uint32_t*)0x10002008u)
#define DISPLAY_FRAMEBUFFER_BASE (*(volatile const uint32_t*)0x10002010u)
#define DISPLAY_PALETTE_BASE (*(volatile const uint32_t*)0x10002014u)
#define DISPLAY_PRESENT (*(volatile uint32_t*)0x10002018u)

#define BLITTER_SOURCE (*(volatile uint32_t*)0x10005000u)
#define BLITTER_DESTINATION (*(volatile uint32_t*)0x10005004u)
#define BLITTER_SOURCE_STRIDE (*(volatile uint32_t*)0x10005008u)
#define BLITTER_DESTINATION_STRIDE (*(volatile uint32_t*)0x1000500cu)
#define BLITTER_WIDTH (*(volatile uint32_t*)0x10005010u)
#define BLITTER_HEIGHT (*(volatile uint32_t*)0x10005014u)
#define BLITTER_COLOR (*(volatile uint32_t*)0x10005018u)
#define BLITTER_TRANSPARENT_COLOR (*(volatile uint32_t*)0x1000501cu)
#define BLITTER_COMMAND (*(volatile uint32_t*)0x10005020u)
#define BLITTER_STATUS (*(volatile const uint32_t*)0x10005024u)

#define BLITTER_COMMAND_FILL 1u
#define BLITTER_COMMAND_COPY 2u
#define BLITTER_COMMAND_COPY_TRANSPARENT 3u
#define BLITTER_STATUS_BUSY 1u

#define FRAME_COUNT 10u
#define SPRITE_WIDTH 32u
#define SPRITE_HEIGHT 32u
#define TRANSPARENT_COLOR 0u

static uint8_t sprite[SPRITE_WIDTH * SPRITE_HEIGHT];

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static void initialize_palette(volatile uint32_t* palette)
{
    palette[0] = 0x00000000u;
    palette[1] = 0x00101830u;
    for (uint32_t i = 2u; i < 256u; ++i)
    {
        const uint32_t red = (i & 0x1fu) << 3u;
        const uint32_t green = ((i >> 2u) & 0x3fu) << 2u;
        const uint32_t blue = ((i >> 5u) & 0x07u) << 5u;
        palette[i] = (red << 16u) | (green << 8u) | blue;
    }
}

static void initialize_sprite(void)
{
    for (uint32_t y = 0u; y < SPRITE_HEIGHT; ++y)
    {
        for (uint32_t x = 0u; x < SPRITE_WIDTH; ++x)
        {
            const uint32_t edge = x < 3u || y < 3u || x >= SPRITE_WIDTH - 3u || y >= SPRITE_HEIGHT - 3u;
            sprite[y * SPRITE_WIDTH + x] = edge != 0u ? TRANSPARENT_COLOR : (uint8_t)(32u + x + y);
        }
    }
}

#if defined(USE_BLITTER)
static void wait_for_blitter(void)
{
    while ((BLITTER_STATUS & BLITTER_STATUS_BUSY) != 0u)
    {
    }
}

static void fill_rectangle(volatile uint8_t* destination, const uint32_t destinationStride, const uint32_t width,
                           const uint32_t height, const uint8_t color)
{
    wait_for_blitter();
    BLITTER_DESTINATION = (uint32_t)(uintptr_t)destination;
    BLITTER_DESTINATION_STRIDE = destinationStride;
    BLITTER_WIDTH = width;
    BLITTER_HEIGHT = height;
    BLITTER_COLOR = color;
    BLITTER_COMMAND = BLITTER_COMMAND_FILL;
}

static void copy_rectangle(const uint8_t* source, const uint32_t sourceStride, volatile uint8_t* destination,
                           const uint32_t destinationStride, const uint32_t width, const uint32_t height)
{
    wait_for_blitter();
    BLITTER_SOURCE = (uint32_t)(uintptr_t)source;
    BLITTER_DESTINATION = (uint32_t)(uintptr_t)destination;
    BLITTER_SOURCE_STRIDE = sourceStride;
    BLITTER_DESTINATION_STRIDE = destinationStride;
    BLITTER_WIDTH = width;
    BLITTER_HEIGHT = height;
    BLITTER_COMMAND = BLITTER_COMMAND_COPY;
}

static void copy_transparent_rectangle(const uint8_t* source, const uint32_t sourceStride,
                                       volatile uint8_t* destination, const uint32_t destinationStride,
                                       const uint32_t width, const uint32_t height, const uint8_t transparentColor)
{
    wait_for_blitter();
    BLITTER_SOURCE = (uint32_t)(uintptr_t)source;
    BLITTER_DESTINATION = (uint32_t)(uintptr_t)destination;
    BLITTER_SOURCE_STRIDE = sourceStride;
    BLITTER_DESTINATION_STRIDE = destinationStride;
    BLITTER_WIDTH = width;
    BLITTER_HEIGHT = height;
    BLITTER_TRANSPARENT_COLOR = transparentColor;
    BLITTER_COMMAND = BLITTER_COMMAND_COPY_TRANSPARENT;
}
#else
static void wait_for_blitter(void) {}

static void fill_rectangle(volatile uint8_t* destination, const uint32_t destinationStride, const uint32_t width,
                           const uint32_t height, const uint8_t color)
{
    for (uint32_t y = 0u; y < height; ++y)
    {
        for (uint32_t x = 0u; x < width; ++x)
        {
            destination[x] = color;
        }
        destination += destinationStride;
    }
}

static void copy_rectangle(const uint8_t* source, const uint32_t sourceStride, volatile uint8_t* destination,
                           const uint32_t destinationStride, const uint32_t width, const uint32_t height)
{
    for (uint32_t y = 0u; y < height; ++y)
    {
        for (uint32_t x = 0u; x < width; ++x)
        {
            destination[x] = source[x];
        }
        source += sourceStride;
        destination += destinationStride;
    }
}

static void copy_transparent_rectangle(const uint8_t* source, const uint32_t sourceStride,
                                       volatile uint8_t* destination, const uint32_t destinationStride,
                                       const uint32_t width, const uint32_t height, const uint8_t transparentColor)
{
    for (uint32_t y = 0u; y < height; ++y)
    {
        for (uint32_t x = 0u; x < width; ++x)
        {
            if (source[x] != transparentColor)
            {
                destination[x] = source[x];
            }
        }
        source += sourceStride;
        destination += destinationStride;
    }
}
#endif

int main(void)
{
    const uint32_t width = DISPLAY_WIDTH;
    const uint32_t height = DISPLAY_HEIGHT;
    const uint32_t stride = DISPLAY_STRIDE;
    volatile uint8_t* const framebuffer = (volatile uint8_t*)DISPLAY_FRAMEBUFFER_BASE;
    volatile uint32_t* const palette = (volatile uint32_t*)DISPLAY_PALETTE_BASE;

    initialize_palette(palette);
    initialize_sprite();

    for (uint32_t frame = 0u; frame < FRAME_COUNT; ++frame)
    {
        fill_rectangle(framebuffer, stride, width, height, (uint8_t)(1u + frame));

        volatile uint8_t* const opaqueDestination = framebuffer + (80u + frame * 5u) * stride + 64u + frame * 11u;
        copy_rectangle(sprite, SPRITE_WIDTH, opaqueDestination, stride, SPRITE_WIDTH, SPRITE_HEIGHT);

        volatile uint8_t* const transparentDestination =
            framebuffer + (240u - frame * 7u) * stride + 400u - frame * 13u;
        copy_transparent_rectangle(sprite, SPRITE_WIDTH, transparentDestination, stride, SPRITE_WIDTH, SPRITE_HEIGHT,
                                   TRANSPARENT_COLOR);

        wait_for_blitter();
        DISPLAY_PRESENT = frame;
    }

#if defined(USE_BLITTER)
    uart_puts("Blitter benchmark complete\n");
#else
    uart_puts("CPU benchmark complete\n");
#endif
    return 0;
}
