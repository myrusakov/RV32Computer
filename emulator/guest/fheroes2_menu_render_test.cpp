#include "agg.h"
#include "agg_file.h"
#include "filesystem.h"
#include "image.h"
#include "image_palette.h"
#include "image_tool.h"
#include "serialize.h"
#include "settings.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr uint32_t icnHeaderSize = 6U;
constexpr std::array<uint32_t, 5> menuButtonFrames{1U, 5U, 9U, 13U, 17U};

constexpr uintptr_t uartData = 0x10000000U;
constexpr uintptr_t displayWidth = 0x10002000U;
constexpr uintptr_t displayHeight = 0x10002004U;
constexpr uintptr_t displayStride = 0x10002008U;
constexpr uintptr_t framebufferAddress = 0x10002010U;
constexpr uintptr_t paletteAddress = 0x10002014U;
constexpr uintptr_t displayPresent = 0x10002018U;

constexpr uintptr_t blitterBase = 0x10005000U;
constexpr uintptr_t blitterSource = blitterBase;
constexpr uintptr_t blitterDestination = blitterBase + 4U;
constexpr uintptr_t blitterSourceStride = blitterBase + 8U;
constexpr uintptr_t blitterDestinationStride = blitterBase + 12U;
constexpr uintptr_t blitterWidth = blitterBase + 16U;
constexpr uintptr_t blitterHeight = blitterBase + 20U;
constexpr uintptr_t blitterCommand = blitterBase + 32U;
constexpr uintptr_t blitterStatus = blitterBase + 36U;
constexpr uint32_t blitterCommandCopy = 2U;
constexpr uint32_t blitterStatusBusy = 1U;

volatile uint32_t& mmio32(const uintptr_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}

void uartPuts(const char* text)
{
    while (*text != '\0')
    {
        mmio32(uartData) = static_cast<uint8_t>(*text++);
    }
}

void uartPutHex(const uint32_t value)
{
    constexpr char digits[] = "0123456789ABCDEF";
    for (int32_t shift = 28; shift >= 0; shift -= 4)
    {
        mmio32(uartData) = static_cast<uint8_t>(digits[(value >> shift) & 0x0FU]);
    }
}

bool decodeIcnFrame(const std::vector<uint8_t>& body, const uint32_t index, fheroes2::Sprite& output)
{
    if (body.size() < icnHeaderSize)
    {
        return false;
    }

    ROStreamBuf imageStream(body);
    const uint32_t count = imageStream.getLE16();
    const uint32_t blockSize = imageStream.getLE32();
    if (count == 0U || index >= count || blockSize == 0U || icnHeaderSize + count * 13U > body.size())
    {
        return false;
    }

    imageStream.seek(icnHeaderSize + index * 13U);
    fheroes2::ICNHeader header;
    imageStream >> header;

    uint32_t dataSize = 0U;
    if (index + 1U < count)
    {
        fheroes2::ICNHeader nextHeader;
        imageStream >> nextHeader;
        if (nextHeader.offsetData < header.offsetData)
        {
            return false;
        }
        dataSize = nextHeader.offsetData - header.offsetData;
    }
    else
    {
        if (blockSize < header.offsetData)
        {
            return false;
        }
        dataSize = blockSize - header.offsetData;
    }

    const uint64_t dataOffset = static_cast<uint64_t>(icnHeaderSize) + header.offsetData;
    if (dataSize == 0U || dataOffset + dataSize > body.size())
    {
        return false;
    }

    const uint8_t* const data = body.data() + dataOffset;
    output = fheroes2::decodeICNSprite(data, data + dataSize, header);
    return !output.empty();
}

void initializePalette(const std::vector<uint8_t>& paletteData)
{
    fheroes2::setGamePalette(paletteData);
    const std::array<fheroes2::RGB, fheroes2::paletteSize> palette = fheroes2::getNormalizedRGBGamePalette();
    const uintptr_t destination = mmio32(paletteAddress);
    for (std::size_t i = 0U; i < palette.size(); ++i)
    {
        mmio32(destination + i * sizeof(uint32_t)) = palette[i].getBGRX();
    }
}

void drawSprite(const fheroes2::Sprite& sprite, fheroes2::Image& output)
{
    fheroes2::Blit(sprite, 0, 0, output, sprite.x(), sprite.y(), sprite.width(), sprite.height());
}

void waitForBlitter()
{
    while ((mmio32(blitterStatus) & blitterStatusBusy) != 0U)
    {
    }
}

void copyToFramebuffer(const fheroes2::Image& image)
{
    waitForBlitter();
    mmio32(blitterSource) = reinterpret_cast<uintptr_t>(image.image());
    mmio32(blitterDestination) = mmio32(framebufferAddress);
    mmio32(blitterSourceStride) = static_cast<uint32_t>(image.width());
    mmio32(blitterDestinationStride) = mmio32(displayStride);
    mmio32(blitterWidth) = static_cast<uint32_t>(image.width());
    mmio32(blitterHeight) = static_cast<uint32_t>(image.height());
    mmio32(blitterCommand) = blitterCommandCopy;
    waitForBlitter();
}

uint32_t checksum(const uint8_t* data, const std::size_t size)
{
    uint32_t value = 0U;
    for (std::size_t i = 0U; i < size; ++i)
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
} // namespace

int main()
{
    if (rv32_filesystem_mount() != 0)
    {
        uartPuts("fheroes2 menu render FAT32 mount failed\n");
        return 1;
    }
    if (mmio32(displayWidth) != 640U || mmio32(displayHeight) != 480U)
    {
        uartPuts("fheroes2 menu render display geometry failed\n");
        return 1;
    }

    Settings::Get().SetProgramPath("/fheroes2");
    AGG::AGGInitializer initializer;
    if (initializer.getOriginalAGGFilePath() != "/data/HEROES2.AGG")
    {
        uartPuts("fheroes2 menu render HEROES2.AGG lookup failed\n");
        return 1;
    }

    const std::vector<uint8_t> palette = AGG::getDataFromAggFile("KB.PAL", false);
    const std::vector<uint8_t> backgroundIcn = AGG::getDataFromAggFile("HEROES.ICN", false);
    const std::vector<uint8_t> buttonsIcn = AGG::getDataFromAggFile("BTNSHNGL.ICN", false);
    if (palette.size() != fheroes2::paletteSizeBytes || backgroundIcn.empty() || buttonsIcn.empty())
    {
        uartPuts("fheroes2 menu render resources failed\n");
        return 1;
    }
    initializePalette(palette);

    fheroes2::Sprite background;
    if (!decodeIcnFrame(backgroundIcn, 0U, background))
    {
        uartPuts("fheroes2 menu background decode failed\n");
        return 1;
    }

    fheroes2::Image screen;
    screen._disableTransformLayer();
    screen.resize(640, 480);
    screen.fill(0U);
    fheroes2::Copy(background, 0, 0, screen, background.x(), background.y(), background.width(), background.height());

    for (const uint32_t frame : menuButtonFrames)
    {
        fheroes2::Sprite button;
        if (!decodeIcnFrame(buttonsIcn, frame, button))
        {
            uartPuts("fheroes2 menu button decode failed\n");
            return 1;
        }
        drawSprite(button, screen);
    }

    copyToFramebuffer(screen);
    mmio32(displayPresent) = 1U;

    const uint32_t imageChecksum = checksum(screen.image(), static_cast<std::size_t>(screen.width()) * screen.height());
    uartPuts("fheroes2 static main menu rendered checksum=0x");
    uartPutHex(imageChecksum);
    uartPuts("\n");
    return 0;
}
