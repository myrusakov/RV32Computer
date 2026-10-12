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
constexpr uintptr_t blitterBase = 0x10005000U;
constexpr uintptr_t blitterSource = blitterBase;
constexpr uintptr_t blitterDestination = blitterBase + 4U;
constexpr uintptr_t blitterSourceStride = blitterBase + 8U;
constexpr uintptr_t blitterDestinationStride = blitterBase + 12U;
constexpr uintptr_t blitterWidth = blitterBase + 16U;
constexpr uintptr_t blitterHeight = blitterBase + 20U;
constexpr uintptr_t blitterColor = blitterBase + 24U;
constexpr uintptr_t blitterCommand = blitterBase + 32U;
constexpr uintptr_t blitterStatus = blitterBase + 36U;
constexpr uintptr_t blitterTransformSource = blitterBase + 40U;
constexpr uintptr_t blitterTransformStride = blitterBase + 44U;
constexpr uint32_t blitterCommandFill = 1U;
constexpr uint32_t blitterCommandCopy = 2U;
constexpr uint32_t blitterCommandCopyTransform = 4U;
constexpr uint32_t blitterStatusBusy = 1U;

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

void waitForBlitter()
{
    while ((mmio32(blitterStatus) & blitterStatusBusy) != 0U)
    {
    }
}

RISCV32_PROFILE_BOUNDARY void fillScreen(fheroes2::Image& screen, const uint8_t color)
{
#if defined(USE_BLITTER_SCREEN_FILL)
    waitForBlitter();
    mmio32(blitterDestination) = reinterpret_cast<uintptr_t>(screen.image());
    mmio32(blitterDestinationStride) = static_cast<uint32_t>(screen.width());
    mmio32(blitterWidth) = static_cast<uint32_t>(screen.width());
    mmio32(blitterHeight) = static_cast<uint32_t>(screen.height());
    mmio32(blitterColor) = color;
    mmio32(blitterCommand) = blitterCommandFill;
    waitForBlitter();
#else
    screen.fill(color);
#endif
}

RISCV32_PROFILE_BOUNDARY void drawSprite(const fheroes2::Image& sprite, fheroes2::Image& screen, const int32_t x,
                                         const int32_t y)
{
#if defined(USE_BLITTER_TRANSFORM_COPY)
    waitForBlitter();
    mmio32(blitterSource) = reinterpret_cast<uintptr_t>(sprite.image());
    mmio32(blitterDestination) = reinterpret_cast<uintptr_t>(screen.image() + y * screen.width() + x);
    mmio32(blitterSourceStride) = static_cast<uint32_t>(sprite.width());
    mmio32(blitterDestinationStride) = static_cast<uint32_t>(screen.width());
    mmio32(blitterWidth) = static_cast<uint32_t>(sprite.width());
    mmio32(blitterHeight) = static_cast<uint32_t>(sprite.height());
    mmio32(blitterTransformSource) = reinterpret_cast<uintptr_t>(sprite.transform());
    mmio32(blitterTransformStride) = static_cast<uint32_t>(sprite.width());
    mmio32(blitterCommand) = blitterCommandCopyTransform;
    waitForBlitter();
#else
    fheroes2::Blit(sprite, screen, x, y, false);
#endif
}

RISCV32_PROFILE_BOUNDARY void copyToFramebuffer(const fheroes2::Image& screen)
{
    const uint32_t stride = mmio32(0x10002008U);
    const uintptr_t framebufferBase = mmio32(0x10002010U);
    const uint8_t* source = screen.image();

#if defined(USE_BLITTER_FRAME_COPY)
    waitForBlitter();
    mmio32(blitterSource) = reinterpret_cast<uintptr_t>(source);
    mmio32(blitterDestination) = framebufferBase;
    mmio32(blitterSourceStride) = static_cast<uint32_t>(screen.width());
    mmio32(blitterDestinationStride) = stride;
    mmio32(blitterWidth) = static_cast<uint32_t>(screen.width());
    mmio32(blitterHeight) = static_cast<uint32_t>(screen.height());
    mmio32(blitterCommand) = blitterCommandCopy;
    waitForBlitter();
#else
    for (int32_t y = 0; y < screen.height(); ++y)
    {
        volatile uint8_t* destination =
            reinterpret_cast<volatile uint8_t*>(framebufferBase + static_cast<uint32_t>(y) * stride);
        for (int32_t x = 0; x < screen.width(); ++x)
        {
            destination[x] = *source++;
        }
    }
#endif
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
        fillScreen(screen, static_cast<uint8_t>(4U + frame));
        for (const fheroes2::Point& position : positions)
        {
            drawSprite(sprite, screen, position.x + static_cast<int32_t>(frame), position.y);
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

#if defined(USE_BLITTER_TRANSFORM_COPY)
    uartPuts("fheroes2 image benchmark transform blitter OK\n");
#elif defined(USE_BLITTER_SCREEN_FILL)
    uartPuts("fheroes2 image benchmark blitter fill and copy OK\n");
#elif defined(USE_BLITTER_FRAME_COPY)
    uartPuts("fheroes2 image benchmark blitter OK\n");
#else
    uartPuts("fheroes2 image benchmark CPU OK\n");
#endif
    return 0;
}
