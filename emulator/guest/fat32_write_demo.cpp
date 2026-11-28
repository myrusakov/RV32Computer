#include "filesystem.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace
{
constexpr std::size_t payloadSize = 1537U;
constexpr unsigned slotCount = 1004;

uint8_t expectedByte(const std::size_t index)
{
    return static_cast<uint8_t>((index * 29U + 17U) & 0xffU);
}

bool verifyFile()
{
    std::FILE* file = std::fopen("/PERSIST.BIN", "rb");
    if (file == nullptr)
    {
        return false;
    }

    std::array<uint8_t, 97> bytes{};
    std::size_t offset = 0U;
    while (offset < payloadSize)
    {
        const std::size_t expectedCount = std::min(bytes.size(), payloadSize - offset);
        const std::size_t count = std::fread(bytes.data(), 1U, expectedCount, file);
        if (count != expectedCount)
        {
            std::fclose(file);
            return false;
        }
        for (std::size_t i = 0U; i < count; ++i)
        {
            if (bytes[i] != expectedByte(offset + i))
            {
                std::fclose(file);
                return false;
            }
        }
        offset += count;
    }
    const bool atEnd = std::fgetc(file) == EOF;
    std::fclose(file);
    return atEnd;
}

bool verifySaveDirectory()
{
    Rv32Directory directory{};
    if (rv32_filesystem_open_directory("/files/save", &directory) != 0)
    {
        return false;
    }

    Rv32DirectoryEntry entry{};
    unsigned numberedSlots = 0;
    int result = 0;
    while ((result = rv32_filesystem_read_directory(&directory, &entry)) > 0)
    {
        if (!entry.isDirectory && std::strncmp(entry.name, "SLOT", 4) == 0 && entry.size == 1)
        {
            ++numberedSlots;
        }
    }

    std::FILE* lastSlot = std::fopen("/files/save/SLOT1004.SAV", "rb");
    if (lastSlot == nullptr)
    {
        return false;
    }
    const bool contentsMatch = std::fgetc(lastSlot) == 'S' && std::fgetc(lastSlot) == EOF;
    const bool closed = std::fclose(lastSlot) == 0;
    return contentsMatch && closed && numberedSlots == slotCount && result == 0;
}

bool fillSaveDirectory()
{
    for (unsigned slot = 1; slot <= slotCount; ++slot)
    {
        char path[32];
        std::snprintf(path, sizeof(path), "/files/save/SLOT%u.SAV", slot);
        std::FILE* file = std::fopen(path, "wb");
        if (file == nullptr)
        {
            return false;
        }
        const bool wrote = std::fputc('S', file) != EOF;
        if (std::fclose(file) != 0 || !wrote)
        {
            return false;
        }
    }

    // Along with the dot entries and numbered saves these files fill the
    // final cluster. Renaming within the directory must still succeed.
    for (const char* path : {"/files/save/STAGING.TMP", "/files/save/OTHER.TMP"})
    {
        std::FILE* file = std::fopen(path, "wb");
        if (file == nullptr || std::fclose(file) != 0)
        {
            return false;
        }
    }
    return rv32_filesystem_replace("/files/save/STAGING.TMP", "/files/save/QUICKSAV.SAV") == 0 && verifySaveDirectory();
}
} // namespace

int main()
{
    if (verifyFile())
    {
        if (verifySaveDirectory())
        {
            std::puts("FAT32 persistent file and 1004 slots read OK");
            return 0;
        }
        std::puts("FAT32 persistent save directory verification failed");
        return 1;
    }

    // Create an older destination first so that the final rename also covers
    // the save-game replacement path, not only creation of a new file.
    std::FILE* oldFile = std::fopen("/PERSIST.BIN", "wb");
    if (oldFile == nullptr || std::fputs("old", oldFile) == EOF || std::fclose(oldFile) != 0)
    {
        std::puts("FAT32 old destination create failed");
        return 1;
    }

    std::FILE* file = std::fopen("/TEMP.BIN", "wb");
    if (file == nullptr)
    {
        std::puts("FAT32 create failed");
        return 1;
    }

    std::array<uint8_t, 97> bytes{};
    std::size_t offset = 0U;
    while (offset < payloadSize)
    {
        const std::size_t count = std::min(bytes.size(), payloadSize - offset);
        for (std::size_t i = 0U; i < count; ++i)
        {
            bytes[i] = expectedByte(offset + i);
        }
        if (std::fwrite(bytes.data(), 1U, count, file) != count)
        {
            std::fclose(file);
            std::puts("FAT32 write failed");
            return 1;
        }
        offset += count;
    }
    if (std::fclose(file) != 0)
    {
        std::puts("FAT32 temporary close failed");
        return 1;
    }
    if (rv32_filesystem_replace("/TEMP.BIN", "/PERSIST.BIN") != 0)
    {
        std::puts("FAT32 replace failed");
        return 1;
    }
    if (!verifyFile())
    {
        std::puts("FAT32 replaced file verification failed");
        return 1;
    }

    if (!fillSaveDirectory())
    {
        std::puts("FAT32 save directory expansion failed");
        return 1;
    }
    std::puts("FAT32 create, multi-cluster write, replace and 1004 slots OK");
    return 0;
}
