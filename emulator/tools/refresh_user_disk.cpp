#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

extern "C"
{
#include "block_storage.h"
#include "fat32.h"
}

namespace
{
using Image = std::vector<std::uint8_t>;
Image* selectedDisk = nullptr;

bool loadDisk(const char* path, Image& disk)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
    {
        return false;
    }
    const std::streamoff length = input.tellg();
    if (length <= 0 || length % BLOCK_STORAGE_SECTOR_SIZE != 0 ||
        static_cast<std::uint64_t>(length) > std::numeric_limits<std::size_t>::max())
    {
        return false;
    }
    disk.resize(static_cast<std::size_t>(length));
    input.seekg(0);
    return static_cast<bool>(input.read(reinterpret_cast<char*>(disk.data()), length));
}

bool transferFile(Image& sourceDisk, Fat32Volume& source, Image& destinationDisk, Fat32Volume& destination,
                  const std::string& path, bool optional)
{
    selectedDisk = &sourceDisk;
    Fat32File input{};
    const auto result = fat32_open_path(&source, path.c_str(), &input);
    if (optional && result == FAT32_ERROR_NOT_FOUND)
    {
        return true;
    }
    if (result != FAT32_OK)
    {
        return false;
    }

    selectedDisk = &destinationDisk;
    Fat32File output{};
    if (fat32_open_path_mode(&destination, path.c_str(), 1, 1, &output) != FAT32_OK)
    {
        return false;
    }
    std::array<std::uint8_t, 64 * 1024> chunk{};
    for (std::uint32_t offset = 0; offset < input.size;)
    {
        selectedDisk = &sourceDisk;
        std::uint32_t read = 0;
        if (fat32_read_at(&source, &input, offset, chunk.data(), static_cast<std::uint32_t>(chunk.size()), &read) != FAT32_OK ||
            read == 0)
        {
            return false;
        }
        selectedDisk = &destinationDisk;
        std::uint32_t written = 0;
        if (fat32_write_at(&destination, &output, offset, chunk.data(), read, &written) != FAT32_OK || written != read)
        {
            return false;
        }
        offset += read;
    }
    return true;
}

bool preserveSaves(Image& sourceDisk, Fat32Volume& source, Image& destinationDisk, Fat32Volume& destination)
{
    constexpr char saveDirectory[] = "/files/save";
    selectedDisk = &sourceDisk;
    Fat32DirectoryIterator iterator{};
    if (fat32_open_directory(&source, saveDirectory, &iterator) != FAT32_OK)
    {
        return false;
    }
    for (;;)
    {
        selectedDisk = &sourceDisk;
        Fat32DirectoryEntry entry{};
        const auto result = fat32_read_directory(&source, &iterator, &entry);
        if (result == FAT32_ERROR_NOT_FOUND)
        {
            return true;
        }
        if (result != FAT32_OK)
        {
            return false;
        }
        const std::string_view name(entry.name);
        if (name == "." || name == "..")
        {
            continue;
        }
        if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0 ||
            !transferFile(sourceDisk, source, destinationDisk, destination, std::string(saveDirectory) + "/" + entry.name, false))
        {
            std::cerr << "Cannot preserve save-directory entry: " << entry.name << '\n';
            return false;
        }
    }
}
} // namespace

extern "C" int block_storage_is_present()
{
    return selectedDisk != nullptr;
}

extern "C" std::uint32_t block_storage_sector_count()
{
    return static_cast<std::uint32_t>(selectedDisk->size() / BLOCK_STORAGE_SECTOR_SIZE);
}

extern "C" int block_storage_read(std::uint32_t firstSector, std::uint32_t count, void* destination)
{
    if (firstSector > block_storage_sector_count() || count > block_storage_sector_count() - firstSector)
    {
        return 0;
    }
    std::memcpy(destination, selectedDisk->data() + static_cast<std::size_t>(firstSector) * BLOCK_STORAGE_SECTOR_SIZE,
                static_cast<std::size_t>(count) * BLOCK_STORAGE_SECTOR_SIZE);
    return 1;
}

extern "C" int block_storage_write(std::uint32_t firstSector, std::uint32_t count, const void* source)
{
    if (firstSector > block_storage_sector_count() || count > block_storage_sector_count() - firstSector)
    {
        return 0;
    }
    std::memcpy(selectedDisk->data() + static_cast<std::size_t>(firstSector) * BLOCK_STORAGE_SECTOR_SIZE, source,
                static_cast<std::size_t>(count) * BLOCK_STORAGE_SECTOR_SIZE);
    return 1;
}

bool refreshUserDisk(const char* basePath, const char* userPath, const char* outputPath)
{
    Image baseDisk;
    Image userDisk;
    if (!loadDisk(basePath, baseDisk) || !loadDisk(userPath, userDisk))
    {
        std::cerr << "Cannot read the base or persistent disk image.\n";
        return false;
    }

    Fat32Volume base{};
    Fat32Volume user{};
    selectedDisk = &baseDisk;
    const auto baseResult = fat32_mount(&base);
    selectedDisk = &userDisk;
    if (baseResult != FAT32_OK || fat32_mount(&user) != FAT32_OK ||
        !transferFile(userDisk, user, baseDisk, base, "/fheroes2.cfg", true) ||
        !preserveSaves(userDisk, user, baseDisk, base))
    {
        std::cerr << "Cannot refresh the disk while preserving user data.\n";
        return false;
    }

    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(baseDisk.data()), static_cast<std::streamsize>(baseDisk.size()));
    output.close();
    if (!output)
    {
        std::cerr << "Cannot write the refreshed disk: " << outputPath << '\n';
        return false;
    }
    return true;
}
