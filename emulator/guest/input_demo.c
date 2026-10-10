#include <stdint.h>

#define UART_TXDATA (*(volatile uint32_t*)0x10000000u)
#define DISPLAY_WIDTH (*(volatile const uint32_t*)0x10002000u)
#define DISPLAY_HEIGHT (*(volatile const uint32_t*)0x10002004u)
#define DISPLAY_STRIDE (*(volatile const uint32_t*)0x10002008u)
#define DISPLAY_FRAMEBUFFER_BASE (*(volatile const uint32_t*)0x10002010u)
#define DISPLAY_PALETTE_BASE (*(volatile const uint32_t*)0x10002014u)
#define DISPLAY_PRESENT (*(volatile uint32_t*)0x10002018u)
#define KEYBOARD_STATUS (*(volatile const uint32_t*)0x10004000u)
#define KEYBOARD_EVENT (*(volatile const uint32_t*)0x10004004u)
#define MOUSE_X (*(volatile const uint32_t*)0x10004008u)
#define MOUSE_Y (*(volatile const uint32_t*)0x1000400cu)
#define MOUSE_BUTTONS (*(volatile const uint32_t*)0x10004010u)
#define MOUSE_WHEEL (*(volatile const uint32_t*)0x10004014u)
#define MOUSE_SEQUENCE (*(volatile const uint32_t*)0x10004018u)

#define KEYBOARD_COUNT_MASK 0xffu
#define KEY_CODE_MASK 0xffffu
#define KEY_PRESSED (1u << 16u)
#define KEY_ESCAPE 0x29u

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TXDATA = (uint8_t)*text;
        ++text;
    }
}

static volatile uint8_t* pixel_at(volatile uint8_t* framebuffer, uint32_t stride, uint32_t x, uint32_t y)
{
    while (y != 0u)
    {
        framebuffer += stride;
        --y;
    }
    return framebuffer + x;
}

int main(void)
{
    const uint32_t width = DISPLAY_WIDTH;
    const uint32_t height = DISPLAY_HEIGHT;
    const uint32_t stride = DISPLAY_STRIDE;
    volatile uint8_t* const framebuffer = (volatile uint8_t*)DISPLAY_FRAMEBUFFER_BASE;
    volatile uint32_t* const palette = (volatile uint32_t*)DISPLAY_PALETTE_BASE;

    palette[0] = 0x00000000u;
    palette[1] = 0x00102040u;
    palette[2] = 0x00ffffffu;
    palette[3] = 0x00ff4040u;

    volatile uint8_t* row = framebuffer;
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            row[x] = 1u;
        }
        row += stride;
    }

    uart_puts("Input demo: move and click the mouse, press Escape to exit\n");
    DISPLAY_PRESENT = 0u;
    uint32_t previousMouseSequence = 0xffffffffu;
    volatile uint8_t* previousCursor = framebuffer;

    for (;;)
    {
        uint32_t frameChanged = 0u;
        while ((KEYBOARD_STATUS & KEYBOARD_COUNT_MASK) != 0u)
        {
            const uint32_t event = KEYBOARD_EVENT;
            if ((event & KEY_PRESSED) != 0u)
            {
                const uint32_t code = event & KEY_CODE_MASK;
                if (code == KEY_ESCAPE)
                {
                    uart_puts("Input demo complete\n");
                    return 0;
                }
                palette[1] = 0x00100020u | ((code << 17u) & 0x00e00000u) | ((code << 8u) & 0x0000e000u) |
                             ((code << 1u) & 0x000000e0u);
                frameChanged = 1u;
            }
        }

        const uint32_t mouseSequence = MOUSE_SEQUENCE;
        if (mouseSequence != previousMouseSequence)
        {
            *previousCursor = 1u;
            const uint32_t x = MOUSE_X;
            const uint32_t y = MOUSE_Y;
            const uint32_t buttons = MOUSE_BUTTONS;
            const uint32_t wheel = MOUSE_WHEEL;
            volatile uint8_t* const cursor = pixel_at(framebuffer, stride, x, y);
            *cursor = buttons != 0u ? 3u : (wheel & 1u) != 0u ? 0u : 2u;
            previousCursor = cursor;
            previousMouseSequence = mouseSequence;
            frameChanged = 1u;
        }
        if (frameChanged != 0u)
        {
            DISPLAY_PRESENT = mouseSequence;
        }
    }
}
