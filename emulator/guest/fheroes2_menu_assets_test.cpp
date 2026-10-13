#include "agg.h"
#include "filesystem.h"
#include "settings.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr std::string_view requiredResources[]{"HEROES.ICN", "BTNSHNGL.ICN", "SHNGANIM.ICN", "ADVMCO.ICN", "KB.PAL"};

void uartPutCharacter(const char character)
{
    *reinterpret_cast<volatile uint32_t*>(0x10000000U) = static_cast<uint8_t>(character);
}

void uartPuts(const std::string_view text)
{
    for (const char character : text)
    {
        uartPutCharacter(character);
    }
}

void uartPutUnsigned(std::size_t value)
{
    char digits[10];
    std::size_t count = 0U;
    do
    {
        digits[count++] = static_cast<char>('0' + value % 10U);
        value /= 10U;
    } while (value != 0U);

    while (count > 0U)
    {
        uartPutCharacter(digits[--count]);
    }
}
} // namespace

int main()
{
    if (rv32_filesystem_mount() != 0)
    {
        uartPuts("fheroes2 menu assets FAT32 mount failed\n");
        return 1;
    }

    Settings::Get().SetProgramPath("/fheroes2");
    AGG::AGGInitializer initializer;
    if (initializer.getOriginalAGGFilePath() != "/data/HEROES2.AGG")
    {
        uartPuts("fheroes2 menu assets HEROES2.AGG lookup failed\n");
        return 1;
    }

    for (const std::string_view resourceName : requiredResources)
    {
        const std::vector<uint8_t> resource = AGG::getDataFromAggFile(std::string(resourceName), false);
        if (resource.empty())
        {
            uartPuts("fheroes2 menu asset missing: ");
            uartPuts(resourceName);
            uartPutCharacter('\n');
            return 1;
        }

        uartPuts("  ");
        uartPuts(resourceName);
        uartPuts(" bytes=");
        uartPutUnsigned(resource.size());
        uartPutCharacter('\n');
    }

    uartPuts("fheroes2 menu AGG resources OK\n");
    return 0;
}
