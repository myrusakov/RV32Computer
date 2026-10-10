#include <stdint.h>

#define UART_TXDATA (*(volatile uint32_t*)0x10000000u)
#define DISPLAY_WIDTH (*(volatile const uint32_t*)0x10002000u)
#define DISPLAY_HEIGHT (*(volatile const uint32_t*)0x10002004u)
#define DISPLAY_STRIDE (*(volatile const uint32_t*)0x10002008u)
#define DISPLAY_FRAMEBUFFER_BASE (*(volatile const uint32_t*)0x10002010u)
#define DISPLAY_PALETTE_BASE (*(volatile const uint32_t*)0x10002014u)
#define DISPLAY_PRESENT (*(volatile uint32_t*)0x10002018u)

#define FRAME_COUNT 10u

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TXDATA = (uint8_t)*text;
        ++text;
    }
}

int main(void)
{
    const uint32_t width = DISPLAY_WIDTH;
    const uint32_t height = DISPLAY_HEIGHT;
    const uint32_t stride = DISPLAY_STRIDE;
    volatile uint8_t* const framebuffer = (volatile uint8_t*)DISPLAY_FRAMEBUFFER_BASE;
    volatile uint32_t* const palette = (volatile uint32_t*)DISPLAY_PALETTE_BASE;

    for (uint32_t i = 0; i < 256u; ++i)
    {
        const uint32_t red = i & 0xe0u;
        const uint32_t green = (i & 0x1cu) << 3u;
        const uint32_t blueBits = i & 0x03u;
        const uint32_t blue = blueBits | (blueBits << 2u) | (blueBits << 4u) | (blueBits << 6u);
        palette[i] = (red << 16u) | (green << 8u) | blue;
    }

    for (uint32_t frame = 0; frame < FRAME_COUNT; ++frame)
    {
        volatile uint8_t* row = framebuffer;
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                row[x] = (uint8_t)(((x >> 2u) + (y >> 1u) + frame) & 0xffu);
            }
            row += stride;
        }
        DISPLAY_PRESENT = frame;
    }

    uart_puts("Framebuffer demo complete\n");
    return 0;
}
