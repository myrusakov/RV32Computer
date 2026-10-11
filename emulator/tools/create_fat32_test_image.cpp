#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace
{
constexpr std::size_t SECTOR_SIZE = 512U;
constexpr uint32_t TOTAL_SECTORS = 67584U;
constexpr uint16_t RESERVED_SECTORS = 32U;
constexpr uint8_t FAT_COUNT = 2U;
constexpr uint32_t FAT_SECTORS = 520U;
constexpr uint32_t DATA_FIRST_SECTOR = RESERVED_SECTORS + FAT_COUNT * FAT_SECTORS;
constexpr uint32_t ROOT_CLUSTER = 2U;
constexpr uint32_t FILE_FIRST_CLUSTER = 3U;
constexpr uint32_t FILE_SIZE = 1300U;
constexpr std::string_view FILE_PATTERN = "RV32 FAT32 multi-cluster file\n";

void writeLe16(std::vector<uint8_t>& image, const std::size_t offset, const uint16_t value)
{
    image[offset] = static_cast<uint8_t>(value);
    image[offset + 1U] = static_cast<uint8_t>(value >> 8U);
}

void writeLe32(std::vector<uint8_t>& image, const std::size_t offset, const uint32_t value)
{
    image[offset] = static_cast<uint8_t>(value);
    image[offset + 1U] = static_cast<uint8_t>(value >> 8U);
    image[offset + 2U] = static_cast<uint8_t>(value >> 16U);
    image[offset + 3U] = static_cast<uint8_t>(value >> 24U);
}

void writeText(std::vector<uint8_t>& image, const std::size_t offset, const std::string_view text)
{
    for (std::size_t i = 0U; i < text.size(); ++i)
    {
        image[offset + i] = static_cast<uint8_t>(text[i]);
    }
}

void writeFatEntry(std::vector<uint8_t>& image, const uint32_t fatIndex, const uint32_t cluster, const uint32_t value)
{
    const std::size_t fatOffset = static_cast<std::size_t>(RESERVED_SECTORS + fatIndex * FAT_SECTORS) * SECTOR_SIZE;
    writeLe32(image, fatOffset + static_cast<std::size_t>(cluster) * 4U, value);
}

void createBootSector(std::vector<uint8_t>& image)
{
    image[0] = 0xebU;
    image[1] = 0x58U;
    image[2] = 0x90U;
    writeText(image, 3U, "RV32EMU ");
    writeLe16(image, 11U, static_cast<uint16_t>(SECTOR_SIZE));
    image[13] = 1U;
    writeLe16(image, 14U, RESERVED_SECTORS);
    image[16] = FAT_COUNT;
    writeLe16(image, 17U, 0U);
    writeLe16(image, 19U, 0U);
    image[21] = 0xf8U;
    writeLe16(image, 22U, 0U);
    writeLe16(image, 24U, 63U);
    writeLe16(image, 26U, 255U);
    writeLe32(image, 28U, 0U);
    writeLe32(image, 32U, TOTAL_SECTORS);
    writeLe32(image, 36U, FAT_SECTORS);
    writeLe16(image, 40U, 0U);
    writeLe16(image, 42U, 0U);
    writeLe32(image, 44U, ROOT_CLUSTER);
    writeLe16(image, 48U, 1U);
    writeLe16(image, 50U, 6U);
    image[64] = 0x80U;
    image[66] = 0x29U;
    writeLe32(image, 67U, 0x52563332U);
    writeText(image, 71U, "RV32 TEST  ");
    writeText(image, 82U, "FAT32   ");
    image[510] = 0x55U;
    image[511] = 0xaaU;

    const std::size_t backupOffset = 6U * SECTOR_SIZE;
    for (std::size_t i = 0U; i < SECTOR_SIZE; ++i)
    {
        image[backupOffset + i] = image[i];
    }
}

void createFileSystemInformation(std::vector<uint8_t>& image)
{
    const std::size_t offset = SECTOR_SIZE;
    writeLe32(image, offset, 0x41615252U);
    writeLe32(image, offset + 484U, 0x61417272U);
    writeLe32(image, offset + 488U, 66508U);
    writeLe32(image, offset + 492U, 6U);
    writeLe32(image, offset + 508U, 0xaa550000U);

    const std::size_t backupOffset = 7U * SECTOR_SIZE;
    for (std::size_t i = 0U; i < SECTOR_SIZE; ++i)
    {
        image[backupOffset + i] = image[offset + i];
    }
}

void createAllocationTables(std::vector<uint8_t>& image)
{
    for (uint32_t fatIndex = 0U; fatIndex < FAT_COUNT; ++fatIndex)
    {
        writeFatEntry(image, fatIndex, 0U, 0x0ffffff8U);
        writeFatEntry(image, fatIndex, 1U, 0x0fffffffU);
        writeFatEntry(image, fatIndex, ROOT_CLUSTER, 0x0fffffffU);
        writeFatEntry(image, fatIndex, FILE_FIRST_CLUSTER, FILE_FIRST_CLUSTER + 1U);
        writeFatEntry(image, fatIndex, FILE_FIRST_CLUSTER + 1U, FILE_FIRST_CLUSTER + 2U);
        writeFatEntry(image, fatIndex, FILE_FIRST_CLUSTER + 2U, 0x0fffffffU);
    }
}

void createRootDirectory(std::vector<uint8_t>& image)
{
    const std::size_t rootOffset = static_cast<std::size_t>(DATA_FIRST_SECTOR) * SECTOR_SIZE;
    writeText(image, rootOffset, "HEROES  TXT");
    image[rootOffset + 11U] = 0x20U;
    writeLe16(image, rootOffset + 20U, static_cast<uint16_t>(FILE_FIRST_CLUSTER >> 16U));
    writeLe16(image, rootOffset + 26U, static_cast<uint16_t>(FILE_FIRST_CLUSTER));
    writeLe32(image, rootOffset + 28U, FILE_SIZE);
}

void createFileContents(std::vector<uint8_t>& image)
{
    const std::size_t firstFileSector = DATA_FIRST_SECTOR + FILE_FIRST_CLUSTER - 2U;
    const std::size_t fileOffset = firstFileSector * SECTOR_SIZE;
    for (std::size_t i = 0U; i < FILE_SIZE; ++i)
    {
        image[fileOffset + i] = static_cast<uint8_t>(FILE_PATTERN[i % FILE_PATTERN.size()]);
    }
}
} // namespace

int main(const int argc, char** const argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: riscv32-fat32-image-builder <output.img>\n";
        return 1;
    }

    std::vector<uint8_t> image(static_cast<std::size_t>(TOTAL_SECTORS) * SECTOR_SIZE, 0U);
    createBootSector(image);
    createFileSystemInformation(image);
    createAllocationTables(image);
    createRootDirectory(image);
    createFileContents(image);

    std::ofstream output(argv[1], std::ios::binary | std::ios::trunc);
    if (!output)
    {
        std::cerr << "Cannot create FAT32 image: " << argv[1] << '\n';
        return 1;
    }

    output.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    if (!output)
    {
        std::cerr << "Cannot write FAT32 image: " << argv[1] << '\n';
        return 1;
    }

    return 0;
}
