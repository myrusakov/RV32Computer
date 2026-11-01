#include "filesystem.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace
{
constexpr std::size_t payloadSize = 1537U;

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
} // namespace

int main()
{
    if (verifyFile())
    {
        std::puts("FAT32 persistent file read OK");
        return 0;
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

    std::puts("FAT32 create, multi-cluster write and replace OK");
    return 0;
}
