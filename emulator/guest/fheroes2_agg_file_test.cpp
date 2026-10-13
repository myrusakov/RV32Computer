#include "agg_file.h"
#include "dir.h"
#include "filesystem.h"
#include "system.h"

#include <cstddef>
#include <cstdint>

namespace
{
constexpr char expectedPayload[] = "RV32 AGG payload";

void uartPuts(const char* text)
{
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000U);
    while (*text != '\0')
    {
        *uart = static_cast<uint8_t>(*text);
        ++text;
    }
}

} // namespace

int main()
{
    if (rv32_filesystem_mount() != 0)
    {
        uartPuts("fheroes2 AGG FAT32 mount failed\n");
        return 1;
    }

    ListFiles archives;
    archives.ReadDir("/data", ".agg");
    if (archives.size() != 2U)
    {
        uartPuts("fheroes2 ListFiles enumeration failed\n");
        return 1;
    }

    ListFiles exactArchive;
    exactArchive.FindFileInDir("/data", "heroes ii data.agg");
    if (exactArchive.size() != 1U || exactArchive.front() != "/data/Heroes II Data.agg")
    {
        uartPuts("fheroes2 ListFiles exact lookup failed\n");
        return 1;
    }

    ListFiles shortArchive;
    shortArchive.FindFileInDir("/data", "heroes~1.agg");
    if (shortArchive.size() != 1U || shortArchive.front() != "/data/Heroes II Data.agg")
    {
        uartPuts("fheroes2 ListFiles short-name lookup failed\n");
        return 1;
    }

    std::string correctedPath;
    if (!System::GetCaseInsensitivePath("/data/heroes ii data.agg", correctedPath) ||
        correctedPath != "/DATA/Heroes II Data.agg")
    {
        uartPuts("fheroes2 case-insensitive path correction failed\n");
        return 1;
    }
    if (!System::GetCaseInsensitivePath("data/heroes~1.agg", correctedPath) ||
        correctedPath != "DATA/Heroes II Data.agg")
    {
        uartPuts("fheroes2 short-name path correction failed\n");
        return 1;
    }
    if (!System::IsDirectory("/data") || System::IsFile("/data") || !System::IsFile("/DATA/HEROES II DATA.AGG") ||
        System::IsDirectory("/DATA/HEROES II DATA.AGG") ||
        System::GetCaseInsensitivePath("/data/missing.agg", correctedPath))
    {
        uartPuts("fheroes2 System path query failed\n");
        return 1;
    }
    if (System::concatPath("/data", "Heroes II Data.agg") != "/data/Heroes II Data.agg")
    {
        uartPuts("fheroes2 path concatenation failed\n");
        return 1;
    }

    fheroes2::AGGFile archive;
    if (!archive.open("/data/Heroes II Data.agg"))
    {
        uartPuts("fheroes2 AGG open failed\n");
        return 1;
    }

    const std::vector<uint8_t> payload = archive.read("MENU.ICN");
    if (payload.size() != sizeof(expectedPayload) - 1U)
    {
        uartPuts("fheroes2 AGG payload size mismatch\n");
        return 1;
    }
    for (std::size_t i = 0U; i < payload.size(); ++i)
    {
        if (payload[i] != static_cast<uint8_t>(expectedPayload[i]))
        {
            uartPuts("fheroes2 AGG payload mismatch\n");
            return 1;
        }
    }

    if (!archive.read("MISSING.BIN").empty())
    {
        uartPuts("fheroes2 AGG missing entry lookup failed\n");
        return 1;
    }

    uartPuts("fheroes2 AGG FAT32 read OK\n");
    return 0;
}
