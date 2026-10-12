#include "image.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace
{
#if defined(__GNUC__) && !defined(__clang__)
#define RISCV32_PROFILE_BOUNDARY __attribute__((noinline, noclone))
#elif defined(__clang__)
#define RISCV32_PROFILE_BOUNDARY __attribute__((noinline))
#else
#define RISCV32_PROFILE_BOUNDARY
#endif

constexpr uint32_t frameCount = 4U;
constexpr int32_t spriteWidth = 64;
constexpr int32_t spriteHeight = 64;

volatile uint32_t& mmio32(const uintptr_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}

void uartPuts(const char* text)
{
    while (*text != '\0')
    {
        mmio32(0x10000000U) = static_cast<uint8_t>(*text);
        ++text;
    }
}

void uartPutHex(const uint32_t value)
{
    static constexpr char digits[] = "0123456789ABCDEF";
    for (int32_t shift = 28; shift >= 0; shift -= 4)
    {
        mmio32(0x10000000U) = static_cast<uint8_t>(digits[(value >> shift) & 0x0FU]);
    }
}

void initializePalette()
{
    const uintptr_t paletteBase = mmio32(0x10002014U);
    for (uint32_t i = 0U; i < 256U; ++i)
    {
        const uint32_t red = (i & 0x1FU) << 3U;
        const uint32_t green = ((i >> 2U) & 0x3FU) << 2U;
        const uint32_t blue = ((i >> 5U) & 0x07U) << 5U;
        mmio32(paletteBase + i * sizeof(uint32_t)) = (red << 16U) | (green << 8U) | blue;
    }
}

void initializeSprite(fheroes2::Image& sprite)
{
    uint8_t* const image = sprite.image();
    uint8_t* const transform = sprite.transform();

    for (int32_t y = 0; y < spriteHeight; ++y)
    {
        for (int32_t x = 0; x < spriteWidth; ++x)
        {
            const size_t offset = static_cast<size_t>(y) * spriteWidth + x;
            image[offset] = static_cast<uint8_t>(32 + ((x * 3 + y * 5) & 0xBF));
            const bool transparent =
                x < 3 || y < 3 || x >= spriteWidth - 3 || y >= spriteHeight - 3 || ((x + y) % 11 == 0);
            transform[offset] = transparent ? 1U : 0U;
        }
    }
}

std::vector<fheroes2::Point> makeSpritePositions()
{
    std::vector<fheroes2::Point> positions;
    positions.reserve(48U);
    for (int32_t y = 0; y < 6; ++y)
    {
        for (int32_t x = 0; x < 8; ++x)
        {
            positions.emplace_back(16 + x * 76, 12 + y * 76);
        }
    }
    return positions;
}

RISCV32_PROFILE_BOUNDARY uint32_t checksum(const uint8_t* data, const size_t size)
{
    uint32_t value = 0U;
    for (size_t i = 0U; i < size; ++i)
    {
        value += data[i];
        value += value << 10U;
        value ^= value >> 6U;
    }
    value += value << 3U;
    value ^= value >> 11U;
    value += value << 15U;
    return value;
}

RISCV32_PROFILE_BOUNDARY void copyToFramebuffer(const fheroes2::Image& screen)
{
    const uint32_t stride = mmio32(0x10002008U);
    const uintptr_t framebufferBase = mmio32(0x10002010U);
    const uint8_t* source = screen.image();

    for (int32_t y = 0; y < screen.height(); ++y)
    {
        volatile uint8_t* destination =
            reinterpret_cast<volatile uint8_t*>(framebufferBase + static_cast<uint32_t>(y) * stride);
        for (int32_t x = 0; x < screen.width(); ++x)
        {
            destination[x] = *source++;
        }
    }
}
} // namespace

int main()
{
    const int32_t width = static_cast<int32_t>(mmio32(0x10002000U));
    const int32_t height = static_cast<int32_t>(mmio32(0x10002004U));
    if (width != 640 || height != 480)
    {
        uartPuts("Unexpected display geometry\n");
        return 1;
    }

    initializePalette();

    fheroes2::Image screen;
    screen._disableTransformLayer();
    screen.resize(width, height);

    fheroes2::Image sprite(spriteWidth, spriteHeight);
    initializeSprite(sprite);
    const std::vector<fheroes2::Point> positions = makeSpritePositions();

    for (uint32_t frame = 0U; frame < frameCount; ++frame)
    {
        screen.fill(static_cast<uint8_t>(4U + frame));
        for (const fheroes2::Point& position : positions)
        {
            fheroes2::Blit(sprite, screen, position.x + static_cast<int32_t>(frame), position.y, false);
        }

        copyToFramebuffer(screen);
        mmio32(0x10002018U) = frame;
    }

    const uint32_t finalChecksum = checksum(screen.image(), static_cast<size_t>(width) * height);
    if (finalChecksum != 0x826C9D27U)
    {
        uartPuts("fheroes2 image benchmark checksum FAILED: 0x");
        uartPutHex(finalChecksum);
        uartPuts("\n");
        return 1;
    }

    uartPuts("fheroes2 image benchmark OK\n");
    return 0;
}
