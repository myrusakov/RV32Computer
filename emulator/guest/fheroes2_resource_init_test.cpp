#include "agg.h"
#include "filesystem.h"
#include "settings.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace
{
constexpr char expectedPayload[] = "RV32 AGG payload";

void uartPuts(const char* text)
{
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000U);
    while (*text != '\0')
    {
        *uart = static_cast<uint8_t>(*text++);
    }
}
} // namespace

int main()
{
    if (rv32_filesystem_mount() != 0)
    {
        uartPuts("fheroes2 resource init FAT32 mount failed\n");
        return 1;
    }

    Settings::Get().SetProgramPath("/fheroes2");

    const ListFiles archives = Settings::FindFiles("data", ".agg", false);
    if (archives.size() != 3U)
    {
        uartPuts("fheroes2 Settings resource search failed\n");
        return 1;
    }

    AGG::AGGInitializer initializer;
    if (initializer.getOriginalAGGFilePath() != "/data/HEROES2.AGG" || !initializer.getExpansionAGGFilePath().empty())
    {
        uartPuts("fheroes2 AGG initializer path failed\n");
        return 1;
    }

    const std::vector<uint8_t> payload = AGG::getDataFromAggFile("MENU.ICN", false);
    if (payload.size() != sizeof(expectedPayload) - 1U)
    {
        uartPuts("fheroes2 initialized AGG payload size failed\n");
        return 1;
    }
    for (std::size_t i = 0U; i < payload.size(); ++i)
    {
        if (payload[i] != static_cast<uint8_t>(expectedPayload[i]))
        {
            uartPuts("fheroes2 initialized AGG payload failed\n");
            return 1;
        }
    }

    uartPuts("fheroes2 Settings and AGG initialization OK\n");
    return 0;
}
