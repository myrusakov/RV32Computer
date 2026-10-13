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
constexpr uint32_t DATA_DIRECTORY_CLUSTER = 3U;
constexpr uint32_t DATA_DIRECTORY_SECOND_CLUSTER = 9U;
constexpr uint32_t AGG_FILE_CLUSTER = 4U;
constexpr uint32_t TEXT_FILE_FIRST_CLUSTER = 5U;
constexpr uint32_t LONG_NAME_AGG_FILE_CLUSTER = 8U;
constexpr uint32_t HEROES2_AGG_FILE_CLUSTER = 10U;
constexpr uint32_t TEXT_FILE_SIZE = 1300U;
constexpr std::string_view TEXT_FILE_PATTERN = "RV32 FAT32 multi-cluster file\n";
constexpr std::string_view AGG_ENTRY_NAME = "MENU.ICN";
constexpr std::string_view AGG_ENTRY_PAYLOAD = "RV32 AGG payload";
constexpr uint32_t AGG_FILE_RECORD_OFFSET = 2U;
constexpr uint32_t AGG_ENTRY_DATA_OFFSET = AGG_FILE_RECORD_OFFSET + 12U;
constexpr uint32_t AGG_NAME_TABLE_SIZE = 15U;
constexpr uint32_t AGG_FILE_SIZE =
    AGG_ENTRY_DATA_OFFSET + static_cast<uint32_t>(AGG_ENTRY_PAYLOAD.size()) + AGG_NAME_TABLE_SIZE;
constexpr std::string_view LONG_AGG_FILE_NAME = "Heroes II Data.agg";
constexpr std::string_view LONG_AGG_SHORT_NAME = "HEROES~1AGG";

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

uint32_t calculateAggFilenameHash(const std::string_view name)
{
    uint32_t hash = 0U;
    uint32_t sum = 0U;
    for (auto iterator = name.rbegin(); iterator != name.rend(); ++iterator)
    {
        char character = *iterator;
        if (character >= 'a' && character <= 'z')
        {
            character = static_cast<char>(character - ('a' - 'A'));
        }
        hash = (hash << 5U) + (hash >> 25U);
        sum += static_cast<uint8_t>(character);
        hash += sum + static_cast<uint8_t>(character);
    }
    return hash;
}

void writeDirectoryEntry(std::vector<uint8_t>& image, const std::size_t offset, const std::string_view shortName,
                         const uint8_t attributes, const uint32_t firstCluster, const uint32_t size)
{
    writeText(image, offset, shortName);
    image[offset + 11U] = attributes;
    writeLe16(image, offset + 20U, static_cast<uint16_t>(firstCluster >> 16U));
    writeLe16(image, offset + 26U, static_cast<uint16_t>(firstCluster));
    writeLe32(image, offset + 28U, size);
}

uint8_t shortNameChecksum(const std::string_view shortName)
{
    uint8_t checksum = 0U;
    for (const char character : shortName)
    {
        checksum = static_cast<uint8_t>(((checksum & 1U) << 7U) | (checksum >> 1U));
        checksum = static_cast<uint8_t>(checksum + static_cast<uint8_t>(character));
    }
    return checksum;
}

std::size_t writeLongNameEntries(std::vector<uint8_t>& image, const std::size_t offset, const std::string_view longName,
                                 const std::string_view shortName)
{
    constexpr std::size_t charactersPerEntry = 13U;
    constexpr std::size_t characterOffsets[charactersPerEntry] = {1U,  3U,  5U,  7U,  9U,  14U, 16U,
                                                                  18U, 20U, 22U, 24U, 28U, 30U};
    const std::size_t entryCount = (longName.size() + charactersPerEntry - 1U) / charactersPerEntry;
    const uint8_t checksum = shortNameChecksum(shortName);
    for (std::size_t diskIndex = 0U; diskIndex < entryCount; ++diskIndex)
    {
        const std::size_t sequence = entryCount - diskIndex;
        const std::size_t entryOffset = offset + diskIndex * 32U;
        image[entryOffset] = static_cast<uint8_t>(sequence | (diskIndex == 0U ? 0x40U : 0U));
        image[entryOffset + 11U] = 0x0fU;
        image[entryOffset + 12U] = 0U;
        image[entryOffset + 13U] = checksum;
        writeLe16(image, entryOffset + 26U, 0U);

        const std::size_t nameOffset = (sequence - 1U) * charactersPerEntry;
        for (std::size_t i = 0U; i < charactersPerEntry; ++i)
        {
            const std::size_t characterIndex = nameOffset + i;
            uint16_t character = 0xffffU;
            if (characterIndex < longName.size())
            {
                character = static_cast<uint8_t>(longName[characterIndex]);
            }
            else if (characterIndex == longName.size())
            {
                character = 0U;
            }
            writeLe16(image, entryOffset + characterOffsets[i], character);
        }
    }
    return offset + entryCount * 32U;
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
    writeLe32(image, offset + 488U, 66504U);
    writeLe32(image, offset + 492U, 10U);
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
        writeFatEntry(image, fatIndex, DATA_DIRECTORY_CLUSTER, DATA_DIRECTORY_SECOND_CLUSTER);
        writeFatEntry(image, fatIndex, AGG_FILE_CLUSTER, 0x0fffffffU);
        writeFatEntry(image, fatIndex, TEXT_FILE_FIRST_CLUSTER, TEXT_FILE_FIRST_CLUSTER + 1U);
        writeFatEntry(image, fatIndex, TEXT_FILE_FIRST_CLUSTER + 1U, TEXT_FILE_FIRST_CLUSTER + 2U);
        writeFatEntry(image, fatIndex, TEXT_FILE_FIRST_CLUSTER + 2U, 0x0fffffffU);
        writeFatEntry(image, fatIndex, LONG_NAME_AGG_FILE_CLUSTER, 0x0fffffffU);
        writeFatEntry(image, fatIndex, DATA_DIRECTORY_SECOND_CLUSTER, 0x0fffffffU);
        writeFatEntry(image, fatIndex, HEROES2_AGG_FILE_CLUSTER, 0x0fffffffU);
    }
}

void createRootDirectory(std::vector<uint8_t>& image)
{
    const std::size_t rootOffset = static_cast<std::size_t>(DATA_FIRST_SECTOR) * SECTOR_SIZE;
    writeDirectoryEntry(image, rootOffset, "HEROES  TXT", 0x20U, TEXT_FILE_FIRST_CLUSTER, TEXT_FILE_SIZE);
    writeDirectoryEntry(image, rootOffset + 32U, "DATA       ", 0x10U, DATA_DIRECTORY_CLUSTER, 0U);
}

void createDataDirectory(std::vector<uint8_t>& image)
{
    const std::size_t directoryOffset =
        static_cast<std::size_t>(DATA_FIRST_SECTOR + DATA_DIRECTORY_CLUSTER - 2U) * SECTOR_SIZE;
    writeDirectoryEntry(image, directoryOffset, ".          ", 0x10U, DATA_DIRECTORY_CLUSTER, 0U);
    writeDirectoryEntry(image, directoryOffset + 32U, "..         ", 0x10U, ROOT_CLUSTER, 0U);
    writeDirectoryEntry(image, directoryOffset + 64U, "TEST    AGG", 0x20U, AGG_FILE_CLUSTER, AGG_FILE_SIZE);
    for (std::size_t deletedEntryOffset = directoryOffset + 96U; deletedEntryOffset < directoryOffset + 448U;
         deletedEntryOffset += 32U)
    {
        image[deletedEntryOffset] = 0xe5U;
    }
    writeLongNameEntries(image, directoryOffset + 448U, LONG_AGG_FILE_NAME, LONG_AGG_SHORT_NAME);

    const std::size_t secondDirectoryOffset =
        static_cast<std::size_t>(DATA_FIRST_SECTOR + DATA_DIRECTORY_SECOND_CLUSTER - 2U) * SECTOR_SIZE;
    writeDirectoryEntry(image, secondDirectoryOffset, LONG_AGG_SHORT_NAME, 0x20U, LONG_NAME_AGG_FILE_CLUSTER,
                        AGG_FILE_SIZE);
    writeDirectoryEntry(image, secondDirectoryOffset + 32U, "HEROES2 AGG", 0x20U, HEROES2_AGG_FILE_CLUSTER,
                        AGG_FILE_SIZE);
}

void createAggFile(std::vector<uint8_t>& image, const uint32_t cluster)
{
    const std::size_t fileOffset = static_cast<std::size_t>(DATA_FIRST_SECTOR + cluster - 2U) * SECTOR_SIZE;
    writeLe16(image, fileOffset, 1U);
    writeLe32(image, fileOffset + AGG_FILE_RECORD_OFFSET, calculateAggFilenameHash(AGG_ENTRY_NAME));
    writeLe32(image, fileOffset + AGG_FILE_RECORD_OFFSET + 4U, AGG_ENTRY_DATA_OFFSET);
    writeLe32(image, fileOffset + AGG_FILE_RECORD_OFFSET + 8U, static_cast<uint32_t>(AGG_ENTRY_PAYLOAD.size()));
    writeText(image, fileOffset + AGG_ENTRY_DATA_OFFSET, AGG_ENTRY_PAYLOAD);
    writeText(image, fileOffset + AGG_FILE_SIZE - AGG_NAME_TABLE_SIZE, AGG_ENTRY_NAME);
}

void createTextFile(std::vector<uint8_t>& image)
{
    const std::size_t firstFileSector = DATA_FIRST_SECTOR + TEXT_FILE_FIRST_CLUSTER - 2U;
    const std::size_t fileOffset = firstFileSector * SECTOR_SIZE;
    for (std::size_t i = 0U; i < TEXT_FILE_SIZE; ++i)
    {
        image[fileOffset + i] = static_cast<uint8_t>(TEXT_FILE_PATTERN[i % TEXT_FILE_PATTERN.size()]);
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
    createDataDirectory(image);
    createAggFile(image, AGG_FILE_CLUSTER);
    createAggFile(image, LONG_NAME_AGG_FILE_CLUSTER);
    createAggFile(image, HEROES2_AGG_FILE_CLUSTER);
    createTextFile(image);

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
