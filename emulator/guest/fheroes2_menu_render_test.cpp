#include "agg.h"
#include "agg_file.h"
#include "filesystem.h"
#include "image.h"
#include "image_palette.h"
#include "image_tool.h"
#include "serialize.h"
#include "settings.h"

#include <algorithm>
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
constexpr std::array<const char*, 5> menuButtonNames{"New Game", "Load Game", "High Scores", "Credits", "Quit"};
constexpr uint32_t menuButtonStateCount = 3U;
constexpr std::array<uint32_t, 4> newGameButtonFrames{0U, 2U, 4U, 6U};
constexpr std::array<const char*, 4> newGameButtonNames{"Standard Game", "Campaign Game", "Multi-Player Game",
                                                        "Cancel"};
constexpr uint32_t newGameButtonStateCount = 2U;
constexpr std::array<const char*, 3> scenarioButtonNames{"Select", "Okay", "Cancel"};
constexpr uint32_t scenarioButtonStateCount = 2U;
constexpr std::array<uint32_t, 5> scenarioDifficultyOffsets{8U, 85U, 161U, 238U, 315U};
constexpr std::size_t maximumMapCount = 5U;
constexpr std::size_t mapSelectionButtonCount = 6U;
constexpr std::size_t requestSpriteCount = 40U;
constexpr uint32_t fontGlyphCount = 96U;
using FontSprites = std::array<fheroes2::Sprite, fontGlyphCount>;
constexpr uint32_t lanternFrameCount = 40U;
constexpr uint32_t lanternAnimatedFrameCount = lanternFrameCount - 1U;
constexpr uint32_t uiTicksPerSecond = 60U;
constexpr uint32_t lanternTicksPerFrame = uiTicksPerSecond / 4U;

constexpr int32_t windowBorderSize = 16;
constexpr int32_t windowBorderEdgeOffset = 43;
constexpr int32_t windowBackgroundOffset = 22;
constexpr int32_t buttonShadowOffsetX = -5;
constexpr int32_t buttonShadowOffsetY = 5;
constexpr int32_t buttonVerticalGap = 10;

enum class MenuScreen : uint8_t
{
    Main,
    NewGame,
    MapSelection,
    ScenarioSetup
};

struct MapInfo
{
    std::array<char, 13> filename{};
    std::array<char, 17> name{};
    uint8_t width{0U};
    uint8_t difficulty{0U};
    uint8_t playerCount{0U};
    uint8_t victoryCondition{0U};
    uint8_t lossCondition{0U};
};

constexpr uintptr_t uartData = 0x10000000U;
constexpr uintptr_t timerCyclesLow = 0x10001000U;
constexpr uintptr_t timerCyclesHigh = 0x10001004U;
constexpr uintptr_t timerFrequencyLow = 0x10001010U;
constexpr uintptr_t timerFrequencyHigh = 0x10001014U;
constexpr uintptr_t timerCompareLow = 0x10001018U;
constexpr uintptr_t timerCompareHigh = 0x1000101CU;
constexpr uintptr_t displayWidth = 0x10002000U;
constexpr uintptr_t displayHeight = 0x10002004U;
constexpr uintptr_t displayStride = 0x10002008U;
constexpr uintptr_t framebufferAddress = 0x10002010U;
constexpr uintptr_t paletteAddress = 0x10002014U;
constexpr uintptr_t displayPresent = 0x10002018U;
constexpr uintptr_t keyboardStatus = 0x10004000U;
constexpr uintptr_t keyboardEvent = 0x10004004U;
constexpr uintptr_t mouseX = 0x10004008U;
constexpr uintptr_t mouseY = 0x1000400CU;
constexpr uintptr_t mouseButtons = 0x10004010U;
constexpr uintptr_t mouseSequence = 0x10004018U;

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

constexpr uint32_t keyboardCountMask = 0xFFU;
constexpr uint32_t keyboardCodeMask = 0xFFFFU;
constexpr uint32_t keyboardPressed = 1U << 16U;
constexpr uint32_t keyEscape = 0x29U;
constexpr uint32_t mouseButtonLeft = 1U;

constexpr uint32_t mstatusMachineInterruptEnable = 1U << 3U;
constexpr uint32_t mieMachineTimerInterruptEnable = 1U << 7U;

volatile uint32_t timerTicks = 0U;
uint64_t nextTimerCompare = 0U;
uint64_t timerIntervalCycles = 0U;

extern "C" void timerInterruptBody();
extern "C" void timerInterruptHandler();

__asm__(".section .text.timer_interrupt_handler,\"ax\",@progbits\n"
        ".align 2\n"
        ".globl timerInterruptHandler\n"
        ".type timerInterruptHandler, @function\n"
        "timerInterruptHandler:\n"
        "  addi sp, sp, -64\n"
        "  sw ra, 0(sp)\n"
        "  sw t0, 4(sp)\n"
        "  sw t1, 8(sp)\n"
        "  sw t2, 12(sp)\n"
        "  sw t3, 16(sp)\n"
        "  sw t4, 20(sp)\n"
        "  sw t5, 24(sp)\n"
        "  sw t6, 28(sp)\n"
        "  sw a0, 32(sp)\n"
        "  sw a1, 36(sp)\n"
        "  sw a2, 40(sp)\n"
        "  sw a3, 44(sp)\n"
        "  sw a4, 48(sp)\n"
        "  sw a5, 52(sp)\n"
        "  sw a6, 56(sp)\n"
        "  sw a7, 60(sp)\n"
        "  call timerInterruptBody\n"
        "  lw ra, 0(sp)\n"
        "  lw t0, 4(sp)\n"
        "  lw t1, 8(sp)\n"
        "  lw t2, 12(sp)\n"
        "  lw t3, 16(sp)\n"
        "  lw t4, 20(sp)\n"
        "  lw t5, 24(sp)\n"
        "  lw t6, 28(sp)\n"
        "  lw a0, 32(sp)\n"
        "  lw a1, 36(sp)\n"
        "  lw a2, 40(sp)\n"
        "  lw a3, 44(sp)\n"
        "  lw a4, 48(sp)\n"
        "  lw a5, 52(sp)\n"
        "  lw a6, 56(sp)\n"
        "  lw a7, 60(sp)\n"
        "  addi sp, sp, 64\n"
        "  mret\n"
        ".size timerInterruptHandler, .-timerInterruptHandler\n");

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

bool decodeButtonFrame(const std::vector<uint8_t>& body, const uint32_t index, fheroes2::Sprite& output)
{
    constexpr int32_t embeddedShadowWidth = 5;
    constexpr int32_t embeddedShadowHeight = 6;

    fheroes2::Sprite original;
    if (!decodeIcnFrame(body, index, original) || original.width() <= embeddedShadowWidth ||
        original.height() <= embeddedShadowHeight)
    {
        return false;
    }

    output.resize(original.width() - embeddedShadowWidth, original.height() - embeddedShadowHeight);
    output.reset();
    fheroes2::Copy(original, embeddedShadowWidth, 0, output, 0, 0, output.width(), output.height());
    return true;
}

bool loadNewGameResources(
    std::array<std::array<fheroes2::Sprite, newGameButtonStateCount>, newGameButtonFrames.size()>& buttonSprites,
    fheroes2::Sprite& horizontalBorder, fheroes2::Sprite& verticalBorder, fheroes2::Sprite& stoneBackground,
    fheroes2::Sprite& redBackground)
{
    const std::vector<uint8_t> buttonsIcn = AGG::getDataFromAggFile("BTNNEWGM.ICN", false);
    const std::vector<uint8_t> horizontalBorderIcn = AGG::getDataFromAggFile("SURDRBKG.ICN", false);
    const std::vector<uint8_t> verticalBorderIcn = AGG::getDataFromAggFile("WINLOSE.ICN", false);
    const std::vector<uint8_t> stoneBackgroundIcn = AGG::getDataFromAggFile("STONEBAK.ICN", false);
    const std::vector<uint8_t> redBackgroundIcn = AGG::getDataFromAggFile("REDBACK.ICN", false);
    if (buttonsIcn.empty() || horizontalBorderIcn.empty() || verticalBorderIcn.empty() || stoneBackgroundIcn.empty() ||
        redBackgroundIcn.empty())
    {
        return false;
    }

    for (std::size_t buttonIndex = 0U; buttonIndex < newGameButtonFrames.size(); ++buttonIndex)
    {
        for (uint32_t state = 0U; state < newGameButtonStateCount; ++state)
        {
            if (!decodeButtonFrame(buttonsIcn, newGameButtonFrames[buttonIndex] + state,
                                   buttonSprites[buttonIndex][state]))
            {
                return false;
            }
        }
    }

    return decodeIcnFrame(horizontalBorderIcn, 0U, horizontalBorder) &&
           decodeIcnFrame(verticalBorderIcn, 0U, verticalBorder) &&
           decodeIcnFrame(stoneBackgroundIcn, 0U, stoneBackground) &&
           decodeIcnFrame(redBackgroundIcn, 0U, redBackground);
}

bool loadMapInfos(std::array<MapInfo, maximumMapCount>& maps, std::size_t& mapCount)
{
    Rv32Directory directory{};
    if (rv32_filesystem_open_directory("/maps", &directory) != 0)
    {
        return false;
    }

    mapCount = 0U;
    Rv32DirectoryEntry entry{};
    while (mapCount < maps.size())
    {
        const int result = rv32_filesystem_read_directory(&directory, &entry);
        if (result < 0)
        {
            return false;
        }
        if (result == 0)
        {
            break;
        }
        if (entry.isDirectory != 0U)
        {
            continue;
        }

        const std::string path = std::string("/maps/") + entry.name;
        const int descriptor = rv32_filesystem_open(path.c_str());
        if (descriptor < 0)
        {
            return false;
        }

        std::array<uint8_t, 318> header{};
        const int32_t bytesRead = rv32_filesystem_read(descriptor, header.data(), header.size());
        rv32_filesystem_close(descriptor);
        if (bytesRead != static_cast<int32_t>(header.size()) || header[0] != 0x5CU || header[1] != 0U ||
            header[2] != 0U || header[3] != 0U)
        {
            return false;
        }

        MapInfo& map = maps[mapCount++];
        std::size_t filenameIndex = 0U;
        while (filenameIndex + 1U < map.filename.size() && entry.name[filenameIndex] != '\0')
        {
            map.filename[filenameIndex] = entry.name[filenameIndex];
            ++filenameIndex;
        }
        map.filename[filenameIndex] = '\0';

        std::size_t nameIndex = 0U;
        while (nameIndex + 1U < map.name.size() && header[58U + nameIndex] != 0U)
        {
            map.name[nameIndex] = static_cast<char>(header[58U + nameIndex]);
            ++nameIndex;
        }
        map.name[nameIndex] = '\0';
        map.width = header[6U];
        map.difficulty = header[4U] <= 4U ? header[4U] : 1U;
        map.playerCount = 0U;
        for (std::size_t color = 0U; color < 6U; ++color)
        {
            map.playerCount += header[8U + color] != 0U ? 1U : 0U;
        }
        map.victoryCondition = header[29U] <= 5U ? header[29U] : 0U;
        map.lossCondition = header[34U] <= 3U ? header[34U] : 0U;
    }

    return mapCount > 0U;
}

bool loadMapSelectionResources(fheroes2::Sprite& panel, fheroes2::Sprite& shadow,
                               std::array<fheroes2::Sprite, requestSpriteCount>& requestSprites,
                               std::array<fheroes2::Sprite, 2>& okayButton, FontSprites& normalFont,
                               FontSprites& smallFont)
{
    const std::vector<uint8_t> panelIcn = AGG::getDataFromAggFile("REQSBKG.ICN", false);
    const std::vector<uint8_t> requestsIcn = AGG::getDataFromAggFile("REQUESTS.ICN", false);
    const std::vector<uint8_t> okayIcn = AGG::getDataFromAggFile("SPANBTN.ICN", false);
    const std::vector<uint8_t> normalFontIcn = AGG::getDataFromAggFile("FONT.ICN", false);
    const std::vector<uint8_t> smallFontIcn = AGG::getDataFromAggFile("SMALFONT.ICN", false);
    if (panelIcn.empty() || requestsIcn.empty() || okayIcn.empty() || normalFontIcn.empty() || smallFontIcn.empty() ||
        !decodeIcnFrame(panelIcn, 0U, panel) || !decodeIcnFrame(panelIcn, 1U, shadow))
    {
        return false;
    }

    for (uint32_t index = 0U; index < requestSprites.size(); ++index)
    {
        if (!decodeIcnFrame(requestsIcn, index, requestSprites[index]))
        {
            return false;
        }
    }
    for (uint32_t state = 0U; state < okayButton.size(); ++state)
    {
        if (!decodeIcnFrame(okayIcn, state, okayButton[state]))
        {
            return false;
        }
    }
    for (uint32_t index = 0U; index < fontGlyphCount; ++index)
    {
        if (!decodeIcnFrame(normalFontIcn, index, normalFont[index]) ||
            !decodeIcnFrame(smallFontIcn, index, smallFont[index]))
        {
            return false;
        }
    }

    return true;
}

bool loadScenarioResources(
    fheroes2::Sprite& scenarioBackground,
    std::array<std::array<fheroes2::Sprite, scenarioButtonStateCount>, scenarioButtonNames.size()>& buttonSprites,
    fheroes2::Sprite& difficultyCursor)
{
    const std::vector<uint8_t> backgroundIcn = AGG::getDataFromAggFile("NGHSBKG.ICN", false);
    const std::vector<uint8_t> extraIcn = AGG::getDataFromAggFile("NGEXTRA.ICN", false);
    const std::vector<uint8_t> okayIcn = AGG::getDataFromAggFile("SPANBTN.ICN", false);
    const std::vector<uint8_t> cancelIcn = AGG::getDataFromAggFile("CPANEL.ICN", false);
    if (backgroundIcn.empty() || extraIcn.empty() || okayIcn.empty() || cancelIcn.empty())
    {
        return false;
    }

    if (!decodeIcnFrame(backgroundIcn, 0U, scenarioBackground) || !decodeIcnFrame(extraIcn, 62U, difficultyCursor))
    {
        return false;
    }

    for (uint32_t state = 0U; state < scenarioButtonStateCount; ++state)
    {
        if (!decodeIcnFrame(extraIcn, 64U + state, buttonSprites[0][state]) ||
            !decodeIcnFrame(okayIcn, state, buttonSprites[1][state]) ||
            !decodeIcnFrame(cancelIcn, 8U + state, buttonSprites[2][state]))
        {
            return false;
        }
    }

    return true;
}

int32_t textWidth(const char* text, const FontSprites& font, const int32_t spaceWidth)
{
    int32_t width = 0;
    while (*text != '\0')
    {
        const uint8_t character = static_cast<uint8_t>(*text++);
        if (character == static_cast<uint8_t>(' '))
        {
            width += spaceWidth;
        }
        else if (character >= 32U && character < 32U + fontGlyphCount)
        {
            const fheroes2::Sprite& glyph = font[character - 32U];
            width += glyph.x() + glyph.width();
        }
    }
    return width;
}

void drawText(const char* text, const FontSprites& font, const int32_t spaceWidth, const int32_t x, const int32_t y,
              fheroes2::Image& output)
{
    int32_t offsetX = x;
    while (*text != '\0')
    {
        const uint8_t character = static_cast<uint8_t>(*text++);
        if (character == static_cast<uint8_t>(' '))
        {
            offsetX += spaceWidth;
        }
        else if (character >= 32U && character < 32U + fontGlyphCount)
        {
            const fheroes2::Sprite& glyph = font[character - 32U];
            fheroes2::Blit(glyph, 0, 0, output, offsetX + glyph.x(), y + glyph.y(), glyph.width(), glyph.height());
            offsetX += glyph.x() + glyph.width();
        }
    }
}

void drawCenteredText(const char* text, const FontSprites& font, const int32_t spaceWidth, const fheroes2::Rect& roi,
                      const int32_t y, fheroes2::Image& output)
{
    drawText(text, font, spaceWidth, roi.x + (roi.width - textWidth(text, font, spaceWidth)) / 2, y, output);
}

void drawMapSelectionButton(const std::size_t index, const uint32_t state,
                            const std::array<fheroes2::Sprite, requestSpriteCount>& requestSprites,
                            const std::array<fheroes2::Sprite, 2>& okayButton,
                            const std::array<fheroes2::Rect, mapSelectionButtonCount>& buttonAreas,
                            fheroes2::Image& screen)
{
    const fheroes2::Sprite& sprite = index < 5U ? requestSprites[9U + index * 2U + state] : okayButton[state];
    const fheroes2::Rect& area = buttonAreas[index];
    fheroes2::Blit(sprite, 0, 0, screen, area.x, area.y, sprite.width(), sprite.height());
}

void renderMapSelectionScene(const fheroes2::Sprite& background,
                             const std::array<fheroes2::Sprite, lanternFrameCount>& lanternFrames,
                             const fheroes2::Sprite& panel, const fheroes2::Sprite& shadow,
                             const std::array<fheroes2::Sprite, requestSpriteCount>& requestSprites,
                             const std::array<fheroes2::Sprite, 2>& okayButton, const FontSprites& normalFont,
                             const std::array<MapInfo, maximumMapCount>& maps, const std::size_t mapCount,
                             const std::size_t selectedMap, std::array<fheroes2::Rect, maximumMapCount>& rowAreas,
                             std::array<fheroes2::Rect, mapSelectionButtonCount>& buttonAreas,
                             std::array<uint32_t, mapSelectionButtonCount>& buttonStates, fheroes2::Image& screen)
{
    const int32_t panelX = (screen.width() - panel.width()) / 2;
    const int32_t panelY = (screen.height() - panel.height()) / 2;

    screen.fill(0U);
    fheroes2::Copy(background, 0, 0, screen, background.x(), background.y(), background.width(), background.height());
    drawSprite(lanternFrames[0], screen);
    drawSprite(lanternFrames[1], screen);
    fheroes2::Blit(shadow, 0, 0, screen, panelX - 16, panelY + 16, shadow.width(), shadow.height());
    fheroes2::Blit(panel, 0, 0, screen, panelX, panelY, panel.width(), panel.height());

    constexpr std::array<int32_t, 5> filterButtonOffsets{36, 98, 160, 222, 284};
    buttonStates.fill(0U);
    buttonStates[4] = 1U;
    for (std::size_t index = 0U; index < 5U; ++index)
    {
        const fheroes2::Sprite& sprite = requestSprites[9U + index * 2U];
        buttonAreas[index] = {panelX + filterButtonOffsets[index], panelY + 23, sprite.width(), sprite.height()};
        drawMapSelectionButton(index, buttonStates[index], requestSprites, okayButton, buttonAreas, screen);
    }
    buttonAreas[5] = {panelX + 140, panelY + 410, okayButton[0].width(), okayButton[0].height()};
    drawMapSelectionButton(5U, 0U, requestSprites, okayButton, buttonAreas, screen);

    for (std::size_t index = 0U; index < mapCount; ++index)
    {
        const int32_t rowY = panelY + 55 + static_cast<int32_t>(index) * 19;
        rowAreas[index] = {panelX + 55, rowY, 270, 19};
        const MapInfo& map = maps[index];
        const uint32_t playersFrame = 19U + std::min<uint32_t>(map.playerCount, 6U);
        const uint32_t sizeFrame = map.width == 36U ? 26U : map.width == 72U ? 27U : map.width == 108U ? 28U : 29U;
        fheroes2::Blit(requestSprites[playersFrame], 0, 0, screen, panelX + 48, rowY + 4,
                       requestSprites[playersFrame].width(), requestSprites[playersFrame].height());
        fheroes2::Blit(requestSprites[sizeFrame], 0, 0, screen, panelX + 67, rowY + 4,
                       requestSprites[sizeFrame].width(), requestSprites[sizeFrame].height());
        const uint32_t victoryFrame = 30U + map.victoryCondition;
        const uint32_t lossFrame = 36U + map.lossCondition;
        fheroes2::Blit(requestSprites[victoryFrame], 0, 0, screen, panelX + 266, rowY + 4,
                       requestSprites[victoryFrame].width(), requestSprites[victoryFrame].height());
        fheroes2::Blit(requestSprites[lossFrame], 0, 0, screen, panelX + 285, rowY + 4,
                       requestSprites[lossFrame].width(), requestSprites[lossFrame].height());

        const int32_t nameWidth = textWidth(map.name.data(), normalFont, 6);
        const int32_t nameX = panelX + 104 + (160 - nameWidth) / 2;
        if (index == selectedMap)
        {
            drawText(">", normalFont, 6, panelX + 91, rowY + 3, screen);
        }
        drawText(map.name.data(), normalFont, 6, nameX, rowY + 3, screen);
    }

    const MapInfo& currentMap = maps[selectedMap];
    drawCenteredText(currentMap.name.data(), normalFont, 6, {panelX + 108, panelY + 265, 160, 18}, panelY + 267,
                     screen);
    drawText("Map difficulty:", normalFont, 6, panelX + 210 - textWidth("Map difficulty:", normalFont, 6), panelY + 293,
             screen);
    constexpr std::array<const char*, 5> difficultyNames{"Easy", "Normal", "Hard", "Expert", "Impossible"};
    drawCenteredText(difficultyNames[currentMap.difficulty], normalFont, 6, {panelX + 220, panelY + 293, 114, 20},
                     panelY + 293, screen);
}

void renderMainMenuScene(
    const fheroes2::Sprite& background, const std::array<fheroes2::Sprite, lanternFrameCount>& lanternFrames,
    const std::array<std::array<fheroes2::Sprite, menuButtonStateCount>, menuButtonFrames.size()>& buttonSprites,
    fheroes2::Image& screen, std::array<uint32_t, menuButtonFrames.size()>& buttonStates, const int32_t hovered)
{
    screen.fill(0U);
    fheroes2::Copy(background, 0, 0, screen, background.x(), background.y(), background.width(), background.height());
    drawSprite(lanternFrames[0], screen);
    drawSprite(lanternFrames[1], screen);

    buttonStates.fill(0U);
    for (std::size_t index = 0U; index < buttonSprites.size(); ++index)
    {
        const uint32_t state = static_cast<int32_t>(index) == hovered ? 1U : 0U;
        buttonStates[index] = state;
        drawSprite(buttonSprites[index][state], screen);
    }
}

void renderDialogWindow(const fheroes2::Sprite& horizontalBorder, const fheroes2::Sprite& verticalBorder,
                        const fheroes2::Sprite& stoneBackground, const fheroes2::Sprite& redBackground,
                        const fheroes2::Rect& window, fheroes2::Image& output)
{
    const int32_t cornerSize = windowBackgroundOffset;
    const int32_t extraCornerSize = windowBorderEdgeOffset - cornerSize;
    const int32_t right = window.x + window.width - cornerSize;
    const int32_t bottom = window.y + window.height - cornerSize;
    const int32_t verticalRight = verticalBorder.width() - cornerSize;
    const int32_t verticalBottom = verticalBorder.height() - cornerSize;

    fheroes2::Copy(stoneBackground, 0, 0, output, window.x + windowBackgroundOffset, window.y + windowBackgroundOffset,
                   window.width - 2 * windowBackgroundOffset, window.height - 2 * windowBackgroundOffset);

    fheroes2::Blit(verticalBorder, 0, 0, output, window.x, window.y, cornerSize, cornerSize);
    fheroes2::Blit(verticalBorder, verticalRight, 0, output, right, window.y, cornerSize, cornerSize);
    fheroes2::Blit(verticalBorder, 0, verticalBottom, output, window.x, bottom, cornerSize, cornerSize);
    fheroes2::Blit(verticalBorder, verticalRight, verticalBottom, output, right, bottom, cornerSize, cornerSize);

    const int32_t rightBorderEdge = verticalBorder.width() - windowBorderEdgeOffset;
    const int32_t bottomBorderEdge = verticalBorder.height() - windowBorderEdgeOffset;
    fheroes2::Blit(verticalBorder, cornerSize, 0, output, window.x + cornerSize, window.y, extraCornerSize, cornerSize);
    fheroes2::Blit(verticalBorder, 0, cornerSize, output, window.x, window.y + cornerSize, cornerSize, extraCornerSize);
    fheroes2::Blit(verticalBorder, rightBorderEdge, 0, output, right - extraCornerSize, window.y, extraCornerSize,
                   cornerSize);
    fheroes2::Blit(verticalBorder, verticalRight, cornerSize, output, right, window.y + cornerSize, cornerSize,
                   extraCornerSize);
    fheroes2::Blit(verticalBorder, cornerSize, verticalBottom, output, window.x + cornerSize, bottom, extraCornerSize,
                   cornerSize);
    fheroes2::Blit(verticalBorder, 0, bottomBorderEdge, output, window.x, bottom - extraCornerSize, cornerSize,
                   extraCornerSize);
    fheroes2::Blit(verticalBorder, rightBorderEdge, verticalBottom, output, right - extraCornerSize, bottom,
                   extraCornerSize, cornerSize);
    fheroes2::Blit(verticalBorder, verticalRight, bottomBorderEdge, output, right, bottom - extraCornerSize, cornerSize,
                   extraCornerSize);

    const int32_t verticalHeight = window.height - 2 * windowBorderEdgeOffset;
    fheroes2::Blit(verticalBorder, 0, windowBorderEdgeOffset, output, window.x, window.y + windowBorderEdgeOffset,
                   cornerSize, verticalHeight);
    fheroes2::Blit(verticalBorder, verticalRight, windowBorderEdgeOffset, output, right,
                   window.y + windowBorderEdgeOffset, cornerSize, verticalHeight);

    const int32_t horizontalWidth = window.width - 2 * windowBorderEdgeOffset;
    const int32_t horizontalSourceX = windowBorderEdgeOffset + windowBorderSize;
    const int32_t horizontalBottom = horizontalBorder.height() - windowBorderSize - cornerSize;
    fheroes2::Blit(horizontalBorder, horizontalSourceX, 0, output, window.x + windowBorderEdgeOffset, window.y,
                   horizontalWidth, cornerSize);
    fheroes2::Blit(horizontalBorder, horizontalSourceX, horizontalBottom, output, window.x + windowBorderEdgeOffset,
                   bottom, horizontalWidth, cornerSize);

    fheroes2::addGradientShadowForArea(output, {window.x, window.y}, window.width, window.height, windowBorderSize);

    constexpr int32_t gemSize = 9;
    fheroes2::Image gem;
    gem.resize(gemSize, gemSize);
    gem.reset();
    fheroes2::Copy(redBackground, 20, 2, gem, 0, 0, gemSize, gemSize);
    fheroes2::Blit(gem, 0, 0, output, window.x + 4, window.y + 2, gemSize, gemSize);
    fheroes2::Blit(gem, 0, 0, output, window.x + window.width - 2 - gemSize, window.y + 2, gemSize, gemSize);
    fheroes2::Blit(gem, 0, 0, output, window.x + 4, window.y + window.height - gemSize - 4, gemSize, gemSize);
    fheroes2::Blit(gem, 0, 0, output, window.x + window.width - 2 - gemSize, window.y + window.height - gemSize - 4,
                   gemSize, gemSize);
}

void renderNewGameScene(
    const fheroes2::Sprite& background, const std::array<fheroes2::Sprite, lanternFrameCount>& lanternFrames,
    const fheroes2::Sprite& horizontalBorder, const fheroes2::Sprite& verticalBorder,
    const fheroes2::Sprite& stoneBackground, const fheroes2::Sprite& redBackground,
    std::array<std::array<fheroes2::Sprite, newGameButtonStateCount>, newGameButtonFrames.size()>& buttonSprites,
    std::array<fheroes2::Rect, newGameButtonFrames.size()>& buttonAreas,
    std::array<uint32_t, newGameButtonFrames.size()>& buttonStates, fheroes2::Image& screen)
{
    screen.fill(0U);
    fheroes2::Copy(background, 0, 0, screen, background.x(), background.y(), background.width(), background.height());
    drawSprite(lanternFrames[0], screen);
    drawSprite(lanternFrames[1], screen);

    const int32_t buttonWidth = buttonSprites[0][0].width();
    const int32_t buttonHeight = buttonSprites[0][0].height();
    const int32_t activeWidth = 52 + buttonWidth;
    const int32_t activeHeight = 43 + buttonHeight + buttonVerticalGap + 3 * buttonHeight + 2 * buttonVerticalGap;
    const fheroes2::Rect activeArea{screen.width() - background.x() - (activeWidth + windowBorderSize) - 8,
                                    background.y() + windowBorderSize + 8, activeWidth, activeHeight};
    const fheroes2::Rect windowArea{activeArea.x - windowBorderSize, activeArea.y - windowBorderSize,
                                    activeArea.width + 2 * windowBorderSize, activeArea.height + 2 * windowBorderSize};
    renderDialogWindow(horizontalBorder, verticalBorder, stoneBackground, redBackground, windowArea, screen);

    buttonStates.fill(0U);
    const int32_t buttonX = activeArea.x + 25;
    const int32_t firstButtonY = activeArea.y + 22;
    for (std::size_t index = 0U; index < 3U; ++index)
    {
        const int32_t buttonY = firstButtonY + static_cast<int32_t>(index) * (buttonHeight + buttonVerticalGap);
        for (fheroes2::Sprite& sprite : buttonSprites[index])
        {
            sprite.setPosition(buttonX, buttonY);
        }
        buttonAreas[index] = {buttonX, buttonY, buttonWidth, buttonHeight};
    }

    const int32_t cancelY = activeArea.y * 2 + activeArea.height - firstButtonY - buttonHeight;
    for (fheroes2::Sprite& sprite : buttonSprites[3])
    {
        sprite.setPosition(buttonX, cancelY);
    }
    buttonAreas[3] = {buttonX, cancelY, buttonWidth, buttonHeight};

    for (std::size_t index = 0U; index < buttonSprites.size(); ++index)
    {
        const fheroes2::Sprite& released = buttonSprites[index][0];
        fheroes2::addGradientShadow(released, screen, {released.x(), released.y()},
                                    {buttonShadowOffsetX, buttonShadowOffsetY});
        drawSprite(released, screen);
    }
}

void renderScenarioScene(
    const fheroes2::Sprite& background, const std::array<fheroes2::Sprite, lanternFrameCount>& lanternFrames,
    fheroes2::Sprite& scenarioBackground,
    std::array<std::array<fheroes2::Sprite, scenarioButtonStateCount>, scenarioButtonNames.size()>& buttonSprites,
    std::array<fheroes2::Rect, scenarioButtonNames.size()>& buttonAreas,
    std::array<uint32_t, scenarioButtonNames.size()>& buttonStates,
    std::array<fheroes2::Image, scenarioButtonNames.size()>& buttonBackgrounds, fheroes2::Sprite& difficultyCursor,
    std::array<fheroes2::Rect, scenarioDifficultyOffsets.size()>& difficultyAreas, const FontSprites& normalFont,
    const FontSprites& smallFont, const MapInfo& currentMap, const uint32_t selectedDifficulty, fheroes2::Image& screen)
{
    constexpr int32_t windowX = 110;
    constexpr int32_t windowY = 25;
    constexpr int32_t activeX = windowX + windowBorderSize;
    constexpr int32_t activeY = windowY + windowBorderSize;
    constexpr int32_t activeWidth = 388;
    constexpr int32_t activeHeight = 397;

    screen.fill(0U);
    fheroes2::Copy(background, 0, 0, screen, background.x(), background.y(), background.width(), background.height());
    drawSprite(lanternFrames[0], screen);
    drawSprite(lanternFrames[1], screen);
    fheroes2::Blit(scenarioBackground, 0, 0, screen, windowX, windowY, scenarioBackground.width(),
                   scenarioBackground.height());

    const fheroes2::Rect activeArea{activeX, activeY, activeWidth, activeHeight};
    drawCenteredText("Scenario:", normalFont, 6, activeArea, activeY + 9, screen);
    drawCenteredText("Game Difficulty:", normalFont, 6, activeArea, activeY + 59, screen);
    drawCenteredText("Opponents:", normalFont, 6, activeArea, activeY + 164, screen);
    drawCenteredText("Class:", normalFont, 6, activeArea, activeY + 248, screen);
    drawCenteredText(currentMap.name.data(), normalFont, 6, {activeX + 14, activeY + 29, 272, 19}, activeY + 29,
                     screen);

    constexpr std::array<const char*, scenarioDifficultyOffsets.size()> difficultyNames{"Easy", "Normal", "Hard",
                                                                                        "Expert", "Impossible"};
    for (std::size_t index = 0U; index < difficultyNames.size(); ++index)
    {
        constexpr int32_t difficultyStep = 77;
        const int32_t centerX = activeX + 8 + 31 + static_cast<int32_t>(index) * difficultyStep;
        const int32_t labelWidth = textWidth(difficultyNames[index], smallFont, 4);
        drawText(difficultyNames[index], smallFont, 4, centerX - labelWidth / 2, activeY + 148, screen);
    }

    const int32_t selectX = activeX + 8 + 371 - 6 - buttonSprites[0][0].width();
    const int32_t selectY = activeY + 24 + 5;
    const int32_t okayX = activeX + 20;
    const int32_t bottomButtonY = activeY + activeHeight - buttonSprites[1][0].height() - 6;
    const int32_t cancelX = activeX + activeWidth - buttonSprites[2][0].width() - 20;
    const std::array<fheroes2::Point, scenarioButtonNames.size()> buttonPositions{
        fheroes2::Point{selectX, selectY}, fheroes2::Point{okayX, bottomButtonY},
        fheroes2::Point{cancelX, bottomButtonY}};

    buttonStates.fill(0U);
    for (std::size_t index = 0U; index < buttonSprites.size(); ++index)
    {
        for (fheroes2::Sprite& sprite : buttonSprites[index])
        {
            sprite.setPosition(buttonPositions[index].x, buttonPositions[index].y);
        }
        buttonAreas[index] = {buttonPositions[index].x, buttonPositions[index].y, buttonSprites[index][0].width(),
                              buttonSprites[index][0].height()};
    }

    for (std::size_t index = 0U; index < difficultyAreas.size(); ++index)
    {
        difficultyAreas[index] = {activeX + static_cast<int32_t>(scenarioDifficultyOffsets[index]), activeY + 78,
                                  difficultyCursor.width(), difficultyCursor.height()};
    }

    const fheroes2::Rect& selectedArea = difficultyAreas[selectedDifficulty];
    difficultyCursor.setPosition(selectedArea.x - 3, selectedArea.y - 3);
    drawSprite(difficultyCursor, screen);

    for (std::size_t index = 0U; index < buttonBackgrounds.size(); ++index)
    {
        const fheroes2::Rect& area = buttonAreas[index];
        buttonBackgrounds[index]._disableTransformLayer();
        buttonBackgrounds[index].resize(area.width, area.height);
        fheroes2::Copy(screen, area.x, area.y, buttonBackgrounds[index], 0, 0, area.width, area.height);
    }
}

uint64_t readMmio64(const uintptr_t lowAddress, const uintptr_t highAddress)
{
    uint32_t highBefore = 0U;
    uint32_t low = 0U;
    uint32_t highAfter = 0U;
    do
    {
        highBefore = mmio32(highAddress);
        low = mmio32(lowAddress);
        highAfter = mmio32(highAddress);
    } while (highBefore != highAfter);

    return (static_cast<uint64_t>(highAfter) << 32U) | low;
}

void setTimerCompare(const uint64_t value)
{
    mmio32(timerCompareLow) = 0xFFFFFFFFU;
    mmio32(timerCompareHigh) = static_cast<uint32_t>(value >> 32U);
    mmio32(timerCompareLow) = static_cast<uint32_t>(value);
}

extern "C" void timerInterruptBody()
{
    ++timerTicks;
    nextTimerCompare += timerIntervalCycles;
    setTimerCompare(nextTimerCompare);
}

bool startUiTimer()
{
    const uint64_t frequency = readMmio64(timerFrequencyLow, timerFrequencyHigh);
    if (frequency == 0U)
    {
        return false;
    }

    timerIntervalCycles = frequency / uiTicksPerSecond;
    if (timerIntervalCycles == 0U)
    {
        return false;
    }

    timerTicks = 0U;
    nextTimerCompare = readMmio64(timerCyclesLow, timerCyclesHigh) + timerIntervalCycles;
    setTimerCompare(nextTimerCompare);

    __asm__ volatile("csrw mtvec, %0"
                     :
                     : "r"(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(timerInterruptHandler)))
                     : "memory");
    __asm__ volatile("csrs mie, %0" : : "r"(mieMachineTimerInterruptEnable) : "memory");
    __asm__ volatile("csrs mstatus, %0" : : "r"(mstatusMachineInterruptEnable) : "memory");
    return true;
}

void stopUiTimer()
{
    __asm__ volatile("csrc mstatus, %0" : : "r"(mstatusMachineInterruptEnable) : "memory");
    __asm__ volatile("csrc mie, %0" : : "r"(mieMachineTimerInterruptEnable) : "memory");
    setTimerCompare(UINT64_MAX);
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

bool copyRegionToFramebuffer(const fheroes2::Image& image, const fheroes2::Rect& region)
{
    if (region.x < 0 || region.y < 0 || region.width <= 0 || region.height <= 0 ||
        region.x + region.width > image.width() || region.y + region.height > image.height())
    {
        return false;
    }

    const uint32_t sourceStride = static_cast<uint32_t>(image.width());
    const uint32_t destinationStride = mmio32(displayStride);
    const uintptr_t source = reinterpret_cast<uintptr_t>(image.image()) +
                             static_cast<uint32_t>(region.y) * sourceStride + static_cast<uint32_t>(region.x);
    const uintptr_t destination = mmio32(framebufferAddress) + static_cast<uint32_t>(region.y) * destinationStride +
                                  static_cast<uint32_t>(region.x);

    waitForBlitter();
    mmio32(blitterSource) = source;
    mmio32(blitterDestination) = destination;
    mmio32(blitterSourceStride) = sourceStride;
    mmio32(blitterDestinationStride) = destinationStride;
    mmio32(blitterWidth) = static_cast<uint32_t>(region.width);
    mmio32(blitterHeight) = static_cast<uint32_t>(region.height);
    mmio32(blitterCommand) = blitterCommandCopy;
    waitForBlitter();
    return true;
}

bool copyImageRegionToFramebuffer(const fheroes2::Image& image, const fheroes2::Rect& sourceRegion,
                                  const int32_t destinationX, const int32_t destinationY)
{
    if (sourceRegion.x < 0 || sourceRegion.y < 0 || sourceRegion.width <= 0 || sourceRegion.height <= 0 ||
        sourceRegion.x + sourceRegion.width > image.width() || sourceRegion.y + sourceRegion.height > image.height() ||
        destinationX < 0 || destinationY < 0 ||
        destinationX + sourceRegion.width > static_cast<int32_t>(mmio32(displayWidth)) ||
        destinationY + sourceRegion.height > static_cast<int32_t>(mmio32(displayHeight)))
    {
        return false;
    }

    const uint32_t sourceStride = static_cast<uint32_t>(image.width());
    const uint32_t destinationStride = mmio32(displayStride);
    const uintptr_t source = reinterpret_cast<uintptr_t>(image.image()) +
                             static_cast<uint32_t>(sourceRegion.y) * sourceStride +
                             static_cast<uint32_t>(sourceRegion.x);
    const uintptr_t destination = mmio32(framebufferAddress) + static_cast<uint32_t>(destinationY) * destinationStride +
                                  static_cast<uint32_t>(destinationX);

    waitForBlitter();
    mmio32(blitterSource) = source;
    mmio32(blitterDestination) = destination;
    mmio32(blitterSourceStride) = sourceStride;
    mmio32(blitterDestinationStride) = destinationStride;
    mmio32(blitterWidth) = static_cast<uint32_t>(sourceRegion.width);
    mmio32(blitterHeight) = static_cast<uint32_t>(sourceRegion.height);
    mmio32(blitterCommand) = blitterCommandCopy;
    waitForBlitter();
    return true;
}

fheroes2::Rect clippedCursorRegion(const fheroes2::Sprite& cursor, const int32_t x, const int32_t y,
                                   const fheroes2::Image& screen)
{
    const int32_t width = x < screen.width() ? std::min(cursor.width(), screen.width() - x) : 0;
    const int32_t height = y < screen.height() ? std::min(cursor.height(), screen.height() - y) : 0;
    return {x, y, width, height};
}

bool drawCursorToFramebuffer(const fheroes2::Image& screen, const fheroes2::Sprite& cursor,
                             fheroes2::Image& cursorBuffer, const int32_t x, const int32_t y)
{
    const fheroes2::Rect region = clippedCursorRegion(cursor, x, y, screen);
    if (region.width <= 0 || region.height <= 0)
    {
        return false;
    }

    fheroes2::Copy(screen, region.x, region.y, cursorBuffer, 0, 0, region.width, region.height);
    fheroes2::Blit(cursor, 0, 0, cursorBuffer, 0, 0, region.width, region.height);
    return copyImageRegionToFramebuffer(cursorBuffer, {0, 0, region.width, region.height}, region.x, region.y);
}

template <std::size_t ButtonCount>
int32_t hoveredButton(const std::array<fheroes2::Rect, ButtonCount>& buttonAreas, const int32_t x, const int32_t y)
{
    for (std::size_t index = 0U; index < buttonAreas.size(); ++index)
    {
        const fheroes2::Rect& area = buttonAreas[index];
        if (x >= area.x && y >= area.y && x < area.x + area.width && y < area.y + area.height)
        {
            return static_cast<int32_t>(index);
        }
    }
    return -1;
}

bool escapePressed()
{
    while ((mmio32(keyboardStatus) & keyboardCountMask) != 0U)
    {
        const uint32_t event = mmio32(keyboardEvent);
        if ((event & keyboardPressed) != 0U && (event & keyboardCodeMask) == keyEscape)
        {
            return true;
        }
    }
    return false;
}

void printMenuAction(const std::size_t buttonIndex)
{
    uartPuts("fheroes2 menu action: ");
    uartPuts(menuButtonNames[buttonIndex]);
    uartPuts("\n");
}

void printNewGameAction(const std::size_t buttonIndex)
{
    uartPuts("fheroes2 new game action: ");
    uartPuts(newGameButtonNames[buttonIndex]);
    uartPuts("\n");
}

void printScenarioAction(const std::size_t buttonIndex)
{
    uartPuts("fheroes2 scenario action: ");
    uartPuts(scenarioButtonNames[buttonIndex]);
    uartPuts("\n");
}

void printDifficultyAction(const std::size_t difficultyIndex)
{
    constexpr std::array<const char*, scenarioDifficultyOffsets.size()> names{"Easy", "Normal", "Hard", "Expert",
                                                                              "Impossible"};
    uartPuts("fheroes2 scenario difficulty: ");
    uartPuts(names[difficultyIndex]);
    uartPuts("\n");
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
    const std::vector<uint8_t> lanternIcn = AGG::getDataFromAggFile("SHNGANIM.ICN", false);
    const std::vector<uint8_t> cursorIcn = AGG::getDataFromAggFile("ADVMCO.ICN", false);
    if (palette.size() != fheroes2::paletteSizeBytes || backgroundIcn.empty() || buttonsIcn.empty() ||
        lanternIcn.empty() || cursorIcn.empty())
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

    std::array<fheroes2::Sprite, lanternFrameCount> lanternFrames;
    for (uint32_t frame = 0U; frame < lanternFrames.size(); ++frame)
    {
        if (!decodeIcnFrame(lanternIcn, frame, lanternFrames[frame]))
        {
            uartPuts("fheroes2 menu lantern decode failed\n");
            return 1;
        }
    }

    std::array<std::array<fheroes2::Sprite, menuButtonStateCount>, menuButtonFrames.size()> buttonSprites;
    std::array<fheroes2::Rect, menuButtonFrames.size()> buttonAreas;
    std::array<uint32_t, menuButtonFrames.size()> buttonStates{};
    for (std::size_t buttonIndex = 0U; buttonIndex < menuButtonFrames.size(); ++buttonIndex)
    {
        for (uint32_t state = 0U; state < menuButtonStateCount; ++state)
        {
            fheroes2::Sprite& button = buttonSprites[buttonIndex][state];
            if (!decodeIcnFrame(buttonsIcn, menuButtonFrames[buttonIndex] + state, button))
            {
                uartPuts("fheroes2 menu button decode failed\n");
                return 1;
            }
        }

        const fheroes2::Sprite& defaultButton = buttonSprites[buttonIndex][0];
        int32_t left = defaultButton.x();
        int32_t top = defaultButton.y();
        int32_t right = defaultButton.x() + defaultButton.width();
        int32_t bottom = defaultButton.y() + defaultButton.height();
        for (uint32_t state = 1U; state < menuButtonStateCount; ++state)
        {
            const fheroes2::Sprite& button = buttonSprites[buttonIndex][state];
            left = std::min(left, button.x());
            top = std::min(top, button.y());
            right = std::max(right, button.x() + button.width());
            bottom = std::max(bottom, button.y() + button.height());
        }
        buttonAreas[buttonIndex] = {left, top, right - left, bottom - top};
    }

    std::array<std::array<fheroes2::Sprite, newGameButtonStateCount>, newGameButtonFrames.size()> newGameButtonSprites;
    std::array<fheroes2::Rect, newGameButtonFrames.size()> newGameButtonAreas;
    std::array<uint32_t, newGameButtonFrames.size()> newGameButtonStates{};
    fheroes2::Sprite horizontalBorder;
    fheroes2::Sprite verticalBorder;
    fheroes2::Sprite stoneBackground;
    fheroes2::Sprite redBackground;
    bool newGameResourcesLoaded = false;

    std::array<MapInfo, maximumMapCount> maps;
    std::size_t mapCount = 0U;
    std::size_t selectedMap = 0U;
    fheroes2::Sprite mapSelectionPanel;
    fheroes2::Sprite mapSelectionShadow;
    std::array<fheroes2::Sprite, requestSpriteCount> requestSprites;
    std::array<fheroes2::Sprite, 2> mapSelectionOkayButton;
    std::array<fheroes2::Rect, maximumMapCount> mapRowAreas;
    std::array<fheroes2::Rect, mapSelectionButtonCount> mapSelectionButtonAreas;
    std::array<uint32_t, mapSelectionButtonCount> mapSelectionButtonStates{};
    bool mapSelectionResourcesLoaded = false;

    fheroes2::Sprite scenarioBackground;
    std::array<std::array<fheroes2::Sprite, scenarioButtonStateCount>, scenarioButtonNames.size()>
        scenarioButtonSprites;
    std::array<fheroes2::Rect, scenarioButtonNames.size()> scenarioButtonAreas;
    std::array<uint32_t, scenarioButtonNames.size()> scenarioButtonStates{};
    std::array<fheroes2::Image, scenarioButtonNames.size()> scenarioButtonBackgrounds;
    fheroes2::Sprite difficultyCursor;
    std::array<fheroes2::Rect, scenarioDifficultyOffsets.size()> difficultyAreas;
    FontSprites normalFont;
    FontSprites smallFont;
    uint32_t selectedDifficulty = 1U;
    bool scenarioResourcesLoaded = false;

    fheroes2::Sprite cursor;
    if (!decodeIcnFrame(cursorIcn, 0U, cursor))
    {
        uartPuts("fheroes2 menu cursor decode failed\n");
        return 1;
    }

    fheroes2::Image cursorBuffer;
    cursorBuffer._disableTransformLayer();
    cursorBuffer.resize(cursor.width(), cursor.height());

    int32_t currentMouseX = static_cast<int32_t>(mmio32(mouseX));
    int32_t currentMouseY = static_cast<int32_t>(mmio32(mouseY));
    uint32_t currentMouseButtons = mmio32(mouseButtons);
    uint32_t previousMouseSequence = mmio32(mouseSequence);
    int32_t pressedButton = -1;
    int32_t pressedDifficulty = -1;
    int32_t pressedMapRow = -1;
    MenuScreen currentScreen = MenuScreen::Main;
    const int32_t initialHoveredButton = hoveredButton(buttonAreas, currentMouseX, currentMouseY);
    renderMainMenuScene(background, lanternFrames, buttonSprites, screen, buttonStates, initialHoveredButton);

    const uint32_t imageChecksum = checksum(screen.image(), static_cast<std::size_t>(screen.width()) * screen.height());
    uartPuts("fheroes2 animated main menu ready checksum=0x");
    uartPutHex(imageChecksum);
    uartPuts("\n");

    copyToFramebuffer(screen);
    if (!drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY))
    {
        uartPuts("fheroes2 menu initial cursor failed\n");
        return 1;
    }
    mmio32(displayPresent) = 1U;

    if (!startUiTimer())
    {
        uartPuts("fheroes2 menu timer requires a fixed --mhz value\n");
        return 1;
    }

    uint32_t renderedTick = 0U;
    uint32_t animationFrame = 0U;
    while (true)
    {
        while (renderedTick == timerTicks)
        {
            __asm__ volatile("wfi" : : : "memory");
        }

        ++renderedTick;

        if (escapePressed())
        {
            if (currentScreen == MenuScreen::ScenarioSetup)
            {
                currentScreen = MenuScreen::NewGame;
                pressedButton = -1;
                pressedDifficulty = -1;
                renderNewGameScene(background, lanternFrames, horizontalBorder, verticalBorder, stoneBackground,
                                   redBackground, newGameButtonSprites, newGameButtonAreas, newGameButtonStates,
                                   screen);
                copyToFramebuffer(screen);
                drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY);
                mmio32(displayPresent) = 1U;
                uartPuts("fheroes2 scenario action: Cancel (Escape)\n");
                continue;
            }
            if (currentScreen == MenuScreen::MapSelection)
            {
                currentScreen = MenuScreen::NewGame;
                pressedButton = -1;
                pressedMapRow = -1;
                renderNewGameScene(background, lanternFrames, horizontalBorder, verticalBorder, stoneBackground,
                                   redBackground, newGameButtonSprites, newGameButtonAreas, newGameButtonStates,
                                   screen);
                copyToFramebuffer(screen);
                drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY);
                mmio32(displayPresent) = 1U;
                uartPuts("fheroes2 map selection action: Cancel (Escape)\n");
                continue;
            }
            if (currentScreen == MenuScreen::NewGame)
            {
                currentScreen = MenuScreen::Main;
                pressedButton = -1;
                const int32_t hovered = hoveredButton(buttonAreas, currentMouseX, currentMouseY);
                renderMainMenuScene(background, lanternFrames, buttonSprites, screen, buttonStates, hovered);
                copyToFramebuffer(screen);
                drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY);
                mmio32(displayPresent) = 1U;
                uartPuts("fheroes2 new game action: Cancel (Escape)\n");
                continue;
            }

            stopUiTimer();
            uartPuts("fheroes2 menu action: Quit (Escape)\n");
            return 0;
        }

        const uint32_t newMouseSequence = mmio32(mouseSequence);
        const bool inputChanged = newMouseSequence != previousMouseSequence;
        const bool animateLantern = currentScreen == MenuScreen::Main && renderedTick % lanternTicksPerFrame == 0U;
#if defined(RV32_AUTO_OPEN_NEW_GAME_SCREEN)
        const bool autoOpenNewGame = (renderedTick == 1U || renderedTick == 3U) && currentScreen == MenuScreen::Main;
        const bool autoCancelNewGame = renderedTick == 2U && currentScreen == MenuScreen::NewGame;
#elif defined(RV32_AUTO_OPEN_SCENARIO_SCREEN)
        const bool autoOpenNewGame = renderedTick == 1U && currentScreen == MenuScreen::Main;
        const bool autoCancelNewGame = false;
        const bool autoOpenMapSelection = renderedTick == 2U && currentScreen == MenuScreen::NewGame;
        const bool autoConfirmMap =
            (renderedTick == 3U || renderedTick == 5U) && currentScreen == MenuScreen::MapSelection;
        const bool autoReturnToMapSelection = renderedTick == 4U && currentScreen == MenuScreen::ScenarioSetup;
#else
        constexpr bool autoOpenNewGame = false;
        constexpr bool autoCancelNewGame = false;
#endif
#if !defined(RV32_AUTO_OPEN_SCENARIO_SCREEN)
        constexpr bool autoOpenMapSelection = false;
        constexpr bool autoConfirmMap = false;
        constexpr bool autoReturnToMapSelection = false;
#endif
        if (!inputChanged && !animateLantern && !autoOpenNewGame && !autoCancelNewGame && !autoOpenMapSelection &&
            !autoConfirmMap && !autoReturnToMapSelection)
        {
            continue;
        }

        const fheroes2::Rect previousCursorRegion = clippedCursorRegion(cursor, currentMouseX, currentMouseY, screen);
        if (!copyRegionToFramebuffer(screen, previousCursorRegion))
        {
            stopUiTimer();
            uartPuts("fheroes2 menu cursor restore failed\n");
            return 1;
        }

        if (animateLantern)
        {
            const uint32_t frameIndex = 1U + animationFrame % lanternAnimatedFrameCount;
            ++animationFrame;
            const fheroes2::Sprite& lantern = lanternFrames[frameIndex];
            drawSprite(lantern, screen);
            if (!copyRegionToFramebuffer(screen, {lantern.x(), lantern.y(), lantern.width(), lantern.height()}))
            {
                stopUiTimer();
                uartPuts("fheroes2 menu lantern region failed\n");
                return 1;
            }
        }

        int32_t selectedButton = -1;
        if (inputChanged)
        {
            const uint32_t previousMouseButtons = currentMouseButtons;
            currentMouseX = static_cast<int32_t>(mmio32(mouseX));
            currentMouseY = static_cast<int32_t>(mmio32(mouseY));
            currentMouseButtons = mmio32(mouseButtons);
            previousMouseSequence = newMouseSequence;

            const int32_t hovered =
                currentScreen == MenuScreen::Main      ? hoveredButton(buttonAreas, currentMouseX, currentMouseY)
                : currentScreen == MenuScreen::NewGame ? hoveredButton(newGameButtonAreas, currentMouseX, currentMouseY)
                : currentScreen == MenuScreen::MapSelection
                    ? hoveredButton(mapSelectionButtonAreas, currentMouseX, currentMouseY)
                    : hoveredButton(scenarioButtonAreas, currentMouseX, currentMouseY);
            const int32_t hoveredDifficulty = currentScreen == MenuScreen::ScenarioSetup
                                                  ? hoveredButton(difficultyAreas, currentMouseX, currentMouseY)
                                                  : -1;
            const int32_t hoveredMapRow = currentScreen == MenuScreen::MapSelection
                                              ? hoveredButton(mapRowAreas, currentMouseX, currentMouseY)
                                              : -1;
            const bool wasLeftDown = (previousMouseButtons & mouseButtonLeft) != 0U;
            const bool isLeftDown = (currentMouseButtons & mouseButtonLeft) != 0U;
            if (!wasLeftDown && isLeftDown)
            {
                pressedButton = hovered;
                pressedDifficulty = hovered >= 0 ? -1 : hoveredDifficulty;
                pressedMapRow = hovered >= 0 ? -1 : hoveredMapRow;
            }
            else if (wasLeftDown && !isLeftDown)
            {
                if (pressedButton >= 0 && pressedButton == hovered)
                {
                    selectedButton = pressedButton;
                }
                else if (pressedDifficulty >= 0 && pressedDifficulty == hoveredDifficulty)
                {
                    selectedDifficulty = static_cast<uint32_t>(pressedDifficulty);
                    printDifficultyAction(selectedDifficulty);
                    renderScenarioScene(background, lanternFrames, scenarioBackground, scenarioButtonSprites,
                                        scenarioButtonAreas, scenarioButtonStates, scenarioButtonBackgrounds,
                                        difficultyCursor, difficultyAreas, normalFont, smallFont, maps[selectedMap],
                                        selectedDifficulty, screen);
                    copyToFramebuffer(screen);
                }
                else if (pressedMapRow >= 0 && pressedMapRow == hoveredMapRow &&
                         static_cast<std::size_t>(pressedMapRow) < mapCount)
                {
                    selectedMap = static_cast<std::size_t>(pressedMapRow);
                    renderMapSelectionScene(background, lanternFrames, mapSelectionPanel, mapSelectionShadow,
                                            requestSprites, mapSelectionOkayButton, normalFont, maps, mapCount,
                                            selectedMap, mapRowAreas, mapSelectionButtonAreas, mapSelectionButtonStates,
                                            screen);
                    copyToFramebuffer(screen);
                }
                pressedButton = -1;
                pressedDifficulty = -1;
                pressedMapRow = -1;
            }

            if (currentScreen == MenuScreen::Main)
            {
                for (std::size_t buttonIndex = 0U; buttonIndex < buttonSprites.size(); ++buttonIndex)
                {
                    uint32_t state = 0U;
                    if (static_cast<int32_t>(buttonIndex) == hovered)
                    {
                        state = isLeftDown && pressedButton == hovered ? 2U : 1U;
                    }

                    if (buttonStates[buttonIndex] == state)
                    {
                        continue;
                    }

                    buttonStates[buttonIndex] = state;
                    drawSprite(buttonSprites[buttonIndex][state], screen);
                    if (!copyRegionToFramebuffer(screen, buttonAreas[buttonIndex]))
                    {
                        stopUiTimer();
                        uartPuts("fheroes2 menu button update failed\n");
                        return 1;
                    }
                }
            }
            else if (currentScreen == MenuScreen::NewGame)
            {
                for (std::size_t buttonIndex = 0U; buttonIndex < newGameButtonSprites.size(); ++buttonIndex)
                {
                    const uint32_t state =
                        isLeftDown && pressedButton == hovered && static_cast<int32_t>(buttonIndex) == hovered ? 1U
                                                                                                               : 0U;
                    if (newGameButtonStates[buttonIndex] == state)
                    {
                        continue;
                    }

                    newGameButtonStates[buttonIndex] = state;
                    drawSprite(newGameButtonSprites[buttonIndex][state], screen);
                    if (!copyRegionToFramebuffer(screen, newGameButtonAreas[buttonIndex]))
                    {
                        stopUiTimer();
                        uartPuts("fheroes2 new game button update failed\n");
                        return 1;
                    }
                }
            }
            else if (currentScreen == MenuScreen::MapSelection)
            {
                for (std::size_t buttonIndex = 0U; buttonIndex < mapSelectionButtonAreas.size(); ++buttonIndex)
                {
                    const uint32_t releasedState = buttonIndex == 4U ? 1U : 0U;
                    const uint32_t state =
                        isLeftDown && pressedButton == hovered && static_cast<int32_t>(buttonIndex) == hovered
                            ? 1U
                            : releasedState;
                    if (mapSelectionButtonStates[buttonIndex] == state)
                    {
                        continue;
                    }
                    mapSelectionButtonStates[buttonIndex] = state;
                    drawMapSelectionButton(buttonIndex, state, requestSprites, mapSelectionOkayButton,
                                           mapSelectionButtonAreas, screen);
                    if (!copyRegionToFramebuffer(screen, mapSelectionButtonAreas[buttonIndex]))
                    {
                        stopUiTimer();
                        uartPuts("fheroes2 map selection button update failed\n");
                        return 1;
                    }
                }
            }
            else
            {
                for (std::size_t buttonIndex = 0U; buttonIndex < scenarioButtonSprites.size(); ++buttonIndex)
                {
                    const uint32_t state =
                        isLeftDown && pressedButton == hovered && static_cast<int32_t>(buttonIndex) == hovered ? 1U
                                                                                                               : 0U;
                    if (scenarioButtonStates[buttonIndex] == state)
                    {
                        continue;
                    }

                    scenarioButtonStates[buttonIndex] = state;
                    if (state == 0U)
                    {
                        const fheroes2::Rect& area = scenarioButtonAreas[buttonIndex];
                        fheroes2::Copy(scenarioButtonBackgrounds[buttonIndex], 0, 0, screen, area.x, area.y, area.width,
                                       area.height);
                    }
                    else
                    {
                        drawSprite(scenarioButtonSprites[buttonIndex][state], screen);
                    }
                    if (!copyRegionToFramebuffer(screen, scenarioButtonAreas[buttonIndex]))
                    {
                        stopUiTimer();
                        uartPuts("fheroes2 scenario button update failed\n");
                        return 1;
                    }
                }
            }
        }

        if (autoOpenNewGame)
        {
            selectedButton = 0;
        }
        else if (autoCancelNewGame)
        {
            selectedButton = static_cast<int32_t>(newGameButtonNames.size() - 1U);
        }
        else if (autoOpenMapSelection || autoReturnToMapSelection)
        {
            selectedButton = 0;
        }
        else if (autoConfirmMap)
        {
            selectedButton = static_cast<int32_t>(mapSelectionButtonCount - 1U);
        }

        if (selectedButton >= 0)
        {
            if (currentScreen == MenuScreen::Main)
            {
                printMenuAction(static_cast<std::size_t>(selectedButton));
                if (selectedButton == 0)
                {
                    if (!newGameResourcesLoaded)
                    {
                        if (!loadNewGameResources(newGameButtonSprites, horizontalBorder, verticalBorder,
                                                  stoneBackground, redBackground))
                        {
                            stopUiTimer();
                            uartPuts("fheroes2 new game resources failed\n");
                            return 1;
                        }
                        newGameResourcesLoaded = true;
                    }
                    renderNewGameScene(background, lanternFrames, horizontalBorder, verticalBorder, stoneBackground,
                                       redBackground, newGameButtonSprites, newGameButtonAreas, newGameButtonStates,
                                       screen);
                    currentScreen = MenuScreen::NewGame;
                    pressedButton = -1;
                    copyToFramebuffer(screen);
                    uartPuts("fheroes2 new game menu ready\n");
                }
                else if (static_cast<std::size_t>(selectedButton) == menuButtonNames.size() - 1U)
                {
                    stopUiTimer();
                    return 0;
                }
            }
            else if (currentScreen == MenuScreen::NewGame)
            {
                printNewGameAction(static_cast<std::size_t>(selectedButton));
                if (selectedButton == 0)
                {
                    if (!mapSelectionResourcesLoaded)
                    {
                        if (!loadMapInfos(maps, mapCount))
                        {
                            stopUiTimer();
                            uartPuts("fheroes2 map data failed\n");
                            return 1;
                        }
                        if (!loadMapSelectionResources(mapSelectionPanel, mapSelectionShadow, requestSprites,
                                                       mapSelectionOkayButton, normalFont, smallFont))
                        {
                            stopUiTimer();
                            uartPuts("fheroes2 map selection resources failed\n");
                            return 1;
                        }
                        mapSelectionResourcesLoaded = true;
                    }
                    renderMapSelectionScene(background, lanternFrames, mapSelectionPanel, mapSelectionShadow,
                                            requestSprites, mapSelectionOkayButton, normalFont, maps, mapCount,
                                            selectedMap, mapRowAreas, mapSelectionButtonAreas, mapSelectionButtonStates,
                                            screen);
                    currentScreen = MenuScreen::MapSelection;
                    pressedButton = -1;
                    pressedMapRow = -1;
                    copyToFramebuffer(screen);
                    uartPuts("fheroes2 map selection ready\n");
                }
                else if (static_cast<std::size_t>(selectedButton) == newGameButtonNames.size() - 1U)
                {
                    const int32_t hovered = hoveredButton(buttonAreas, currentMouseX, currentMouseY);
                    renderMainMenuScene(background, lanternFrames, buttonSprites, screen, buttonStates, hovered);
                    currentScreen = MenuScreen::Main;
                    pressedButton = -1;
                    copyToFramebuffer(screen);
                }
            }
            else if (currentScreen == MenuScreen::MapSelection)
            {
                if (static_cast<std::size_t>(selectedButton) == mapSelectionButtonCount - 1U)
                {
                    if (!scenarioResourcesLoaded)
                    {
                        if (!loadScenarioResources(scenarioBackground, scenarioButtonSprites, difficultyCursor))
                        {
                            stopUiTimer();
                            uartPuts("fheroes2 scenario resources failed\n");
                            return 1;
                        }
                        scenarioResourcesLoaded = true;
                    }
                    selectedDifficulty = maps[selectedMap].difficulty;
                    renderScenarioScene(background, lanternFrames, scenarioBackground, scenarioButtonSprites,
                                        scenarioButtonAreas, scenarioButtonStates, scenarioButtonBackgrounds,
                                        difficultyCursor, difficultyAreas, normalFont, smallFont, maps[selectedMap],
                                        selectedDifficulty, screen);
                    currentScreen = MenuScreen::ScenarioSetup;
                    pressedButton = -1;
                    pressedMapRow = -1;
                    copyToFramebuffer(screen);
                    uartPuts("fheroes2 map selection action: Okay\n");
                    uartPuts("fheroes2 scenario setup ready\n");
                }
                else
                {
                    uartPuts("fheroes2 map selection filter selected\n");
                }
            }
            else
            {
                printScenarioAction(static_cast<std::size_t>(selectedButton));
                if (selectedButton == 0)
                {
                    renderMapSelectionScene(background, lanternFrames, mapSelectionPanel, mapSelectionShadow,
                                            requestSprites, mapSelectionOkayButton, normalFont, maps, mapCount,
                                            selectedMap, mapRowAreas, mapSelectionButtonAreas, mapSelectionButtonStates,
                                            screen);
                    currentScreen = MenuScreen::MapSelection;
                    pressedButton = -1;
                    pressedMapRow = -1;
                    copyToFramebuffer(screen);
                }
                else if (static_cast<std::size_t>(selectedButton) == scenarioButtonNames.size() - 1U)
                {
                    renderNewGameScene(background, lanternFrames, horizontalBorder, verticalBorder, stoneBackground,
                                       redBackground, newGameButtonSprites, newGameButtonAreas, newGameButtonStates,
                                       screen);
                    currentScreen = MenuScreen::NewGame;
                    pressedButton = -1;
                    pressedDifficulty = -1;
                    copyToFramebuffer(screen);
                }
            }
        }

        if (!drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY))
        {
            stopUiTimer();
            uartPuts("fheroes2 menu cursor update failed\n");
            return 1;
        }
        mmio32(displayPresent) = 1U;
    }
}
