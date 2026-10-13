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
constexpr uint32_t lanternFrameCount = 40U;
constexpr uint32_t lanternAnimatedFrameCount = lanternFrameCount - 1U;
constexpr uint32_t uiTicksPerSecond = 60U;
constexpr uint32_t lanternTicksPerFrame = uiTicksPerSecond / 4U;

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

int32_t hoveredButton(const std::array<fheroes2::Rect, menuButtonFrames.size()>& buttonAreas, const int32_t x,
                      const int32_t y)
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

    drawSprite(lanternFrames[0], screen);
    drawSprite(lanternFrames[1], screen);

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
        drawSprite(defaultButton, screen);
    }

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

    const int32_t initialHoveredButton = hoveredButton(buttonAreas, currentMouseX, currentMouseY);
    if (initialHoveredButton >= 0)
    {
        buttonStates[static_cast<std::size_t>(initialHoveredButton)] = 1U;
        drawSprite(buttonSprites[static_cast<std::size_t>(initialHoveredButton)][1], screen);
    }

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
            stopUiTimer();
            uartPuts("fheroes2 menu action: Quit (Escape)\n");
            return 0;
        }

        const uint32_t newMouseSequence = mmio32(mouseSequence);
        const bool inputChanged = newMouseSequence != previousMouseSequence;
        const bool animateLantern = renderedTick % lanternTicksPerFrame == 0U;
        if (!inputChanged && !animateLantern)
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

            const int32_t hovered = hoveredButton(buttonAreas, currentMouseX, currentMouseY);
            const bool wasLeftDown = (previousMouseButtons & mouseButtonLeft) != 0U;
            const bool isLeftDown = (currentMouseButtons & mouseButtonLeft) != 0U;
            if (!wasLeftDown && isLeftDown)
            {
                pressedButton = hovered;
            }
            else if (wasLeftDown && !isLeftDown)
            {
                if (pressedButton >= 0 && pressedButton == hovered)
                {
                    selectedButton = pressedButton;
                }
                pressedButton = -1;
            }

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

        if (!drawCursorToFramebuffer(screen, cursor, cursorBuffer, currentMouseX, currentMouseY))
        {
            stopUiTimer();
            uartPuts("fheroes2 menu cursor update failed\n");
            return 1;
        }
        mmio32(displayPresent) = 1U;

        if (selectedButton >= 0)
        {
            printMenuAction(static_cast<std::size_t>(selectedButton));
            if (static_cast<std::size_t>(selectedButton) == menuButtonNames.size() - 1U)
            {
                stopUiTimer();
                return 0;
            }
        }
    }
}
