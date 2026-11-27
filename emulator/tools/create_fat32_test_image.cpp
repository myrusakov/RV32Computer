#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t SECTOR_SIZE = 512U;
constexpr uint32_t TOTAL_SECTORS = 262144U;
constexpr uint16_t RESERVED_SECTORS = 32U;
constexpr uint8_t FAT_COUNT = 2U;
constexpr uint32_t FAT_SECTORS = (TOTAL_SECTORS * sizeof(uint32_t) + SECTOR_SIZE - 1U) / SECTOR_SIZE;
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
constexpr std::string_view LONG_AGG_FILE_NAME = "Heroes II Data.agg";
constexpr std::string_view LONG_AGG_SHORT_NAME = "HEROES~1AGG";
constexpr std::size_t AGG_FILENAME_SIZE = 15U;

struct SyntheticAggEntry
{
    std::string_view name;
    std::string_view payload;
};

struct ImportedFile
{
    std::string path;
    std::string shortName;
    std::vector<uint8_t> contents;
    uint32_t firstCluster{0U};
};

struct ImportedDirectory
{
    std::vector<ImportedFile> files;
    uint32_t firstCluster{0U};
    uint32_t clusterCount{0U};
};

constexpr std::array<SyntheticAggEntry, 6> SYNTHETIC_AGG_ENTRIES{{
    {"MENU.ICN", "RV32 AGG payload"},
    {"HEROES.ICN", "RV32 synthetic HEROES.ICN"},
    {"BTNSHNGL.ICN", "RV32 synthetic BTNSHNGL.ICN"},
    {"SHNGANIM.ICN", "RV32 synthetic SHNGANIM.ICN"},
    {"ADVMCO.ICN", "RV32 synthetic ADVMCO.ICN"},
    {"KB.PAL", "RV32 synthetic KB.PAL"},
}};

constexpr std::array<std::string_view, 18> REQUIRED_MENU_RESOURCES{
    "HEROES.ICN",  "BTNSHNGL.ICN", "SHNGANIM.ICN", "ADVMCO.ICN",  "BTNNEWGM.ICN", "SURDRBKG.ICN",
    "WINLOSE.ICN", "STONEBAK.ICN", "REDBACK.ICN",  "NGHSBKG.ICN", "NGEXTRA.ICN",  "SPANBTN.ICN",
    "CPANEL.ICN",  "FONT.ICN",     "SMALFONT.ICN", "REQSBKG.ICN", "REQUESTS.ICN", "KB.PAL"};

void writeLe16(std::vector<uint8_t>& bytes, const std::size_t offset, const uint16_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1U] = static_cast<uint8_t>(value >> 8U);
}

void writeLe32(std::vector<uint8_t>& bytes, const std::size_t offset, const uint32_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1U] = static_cast<uint8_t>(value >> 8U);
    bytes[offset + 2U] = static_cast<uint8_t>(value >> 16U);
    bytes[offset + 3U] = static_cast<uint8_t>(value >> 24U);
}

uint16_t readLe16(const std::vector<uint8_t>& bytes, const std::size_t offset)
{
    return static_cast<uint16_t>(bytes[offset]) |
           static_cast<uint16_t>(static_cast<uint16_t>(bytes[offset + 1U]) << 8U);
}

uint32_t readLe32(const std::vector<uint8_t>& bytes, const std::size_t offset)
{
    return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<uint32_t>(bytes[offset + 2U]) << 16U) | (static_cast<uint32_t>(bytes[offset + 3U]) << 24U);
}

void writeText(std::vector<uint8_t>& bytes, const std::size_t offset, const std::string_view text)
{
    for (std::size_t i = 0U; i < text.size(); ++i)
    {
        bytes[offset + i] = static_cast<uint8_t>(text[i]);
    }
}

void writeBytes(std::vector<uint8_t>& destination, const std::size_t offset, const std::vector<uint8_t>& source)
{
    for (std::size_t i = 0U; i < source.size(); ++i)
    {
        destination[offset + i] = source[i];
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

uint32_t clusterCountForSize(const std::size_t size)
{
    return static_cast<uint32_t>((size + SECTOR_SIZE - 1U) / SECTOR_SIZE);
}

std::size_t clusterOffset(const uint32_t cluster)
{
    return static_cast<std::size_t>(DATA_FIRST_SECTOR + cluster - 2U) * SECTOR_SIZE;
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

std::vector<uint8_t> createSyntheticAgg()
{
    constexpr std::size_t recordSize = 12U;
    const std::size_t recordsOffset = 2U;
    const std::size_t payloadOffset = recordsOffset + SYNTHETIC_AGG_ENTRIES.size() * recordSize;
    std::size_t payloadSize = 0U;
    for (const SyntheticAggEntry& entry : SYNTHETIC_AGG_ENTRIES)
    {
        payloadSize += entry.payload.size();
    }

    const std::size_t namesOffset = payloadOffset + payloadSize;
    std::vector<uint8_t> archive(namesOffset + SYNTHETIC_AGG_ENTRIES.size() * AGG_FILENAME_SIZE, 0U);
    writeLe16(archive, 0U, static_cast<uint16_t>(SYNTHETIC_AGG_ENTRIES.size()));

    std::size_t currentPayloadOffset = payloadOffset;
    for (std::size_t i = 0U; i < SYNTHETIC_AGG_ENTRIES.size(); ++i)
    {
        const SyntheticAggEntry& entry = SYNTHETIC_AGG_ENTRIES[i];
        const std::size_t recordOffset = recordsOffset + i * recordSize;
        writeLe32(archive, recordOffset, calculateAggFilenameHash(entry.name));
        writeLe32(archive, recordOffset + 4U, static_cast<uint32_t>(currentPayloadOffset));
        writeLe32(archive, recordOffset + 8U, static_cast<uint32_t>(entry.payload.size()));
        writeText(archive, currentPayloadOffset, entry.payload);
        writeText(archive, namesOffset + i * AGG_FILENAME_SIZE, entry.name);
        currentPayloadOffset += entry.payload.size();
    }

    return archive;
}

bool readFile(const std::string& path, std::vector<uint8_t>& contents)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
    {
        std::cerr << "Cannot open file: " << path << '\n';
        return false;
    }

    const std::streamoff size = input.tellg();
    if (size <= 0 || static_cast<uint64_t>(size) > std::numeric_limits<uint32_t>::max())
    {
        std::cerr << "File has an invalid size: " << path << '\n';
        return false;
    }

    contents.resize(static_cast<std::size_t>(size));
    input.seekg(0, std::ios::beg);
    input.read(reinterpret_cast<char*>(contents.data()), size);
    if (!input)
    {
        std::cerr << "Cannot read file: " << path << '\n';
        return false;
    }

    return true;
}

bool makeFatShortName(const std::string& path, const std::vector<ImportedFile>& existingMaps, std::string& shortName)
{
    const std::size_t separator = path.find_last_of("/\\");
    const std::string filename = path.substr(separator == std::string::npos ? 0U : separator + 1U);
    const std::size_t dot = filename.find_last_of('.');
    const std::string base = filename.substr(0U, dot);
    const std::string extension = dot == std::string::npos ? std::string{} : filename.substr(dot + 1U);
    if (base.empty() || extension.size() > 3U)
    {
        std::cerr << "Filename is not FAT 8.3 compatible: " << filename << '\n';
        return false;
    }

    const auto uppercaseAscii = [](std::string text)
    {
        for (char& character : text)
        {
            if (character >= 'a' && character <= 'z')
            {
                character = static_cast<char>(character - ('a' - 'A'));
            }
        }
        return text;
    };

    const std::string uppercaseBase = uppercaseAscii(base);
    const std::string uppercaseExtension = uppercaseAscii(extension);
    const auto makeCandidate = [&uppercaseExtension](const std::string_view candidateBase)
    {
        std::string candidate(11U, ' ');
        candidate.replace(0U, candidateBase.size(), candidateBase);
        candidate.replace(8U, uppercaseExtension.size(), uppercaseExtension);
        return candidate;
    };
    const auto isUsed = [&existingMaps](const std::string& candidate)
    {
        return std::any_of(existingMaps.begin(), existingMaps.end(),
                           [&candidate](const ImportedFile& file) { return file.shortName == candidate; });
    };

    if (uppercaseBase.size() <= 8U)
    {
        shortName = makeCandidate(uppercaseBase);
        if (!isUsed(shortName))
        {
            return true;
        }
    }

    for (uint32_t aliasIndex = 1U; aliasIndex < 1000000U; ++aliasIndex)
    {
        const std::string suffix = "~" + std::to_string(aliasIndex);
        if (suffix.size() >= 8U)
        {
            break;
        }

        const std::string aliasBase = uppercaseBase.substr(0U, 8U - suffix.size()) + suffix;
        shortName = makeCandidate(aliasBase);
        if (!isUsed(shortName))
        {
            return true;
        }
    }

    std::cerr << "Cannot generate a unique FAT short name for map: " << filename << '\n';
    return false;
}

bool validateImportedAgg(const std::vector<uint8_t>& archive, const bool isBaseArchive)
{
    constexpr std::size_t recordSize = 12U;
    const char* const archiveName = isBaseArchive ? "HEROES2.AGG" : "HEROES2X.AGG";
    if (archive.size() < 2U)
    {
        std::cerr << archiveName << " is too small\n";
        return false;
    }

    const std::size_t count = readLe16(archive, 0U);
    const std::size_t recordsSize = count * recordSize;
    const std::size_t namesSize = count * AGG_FILENAME_SIZE;
    if (count == 0U || recordsSize > archive.size() - 2U || namesSize >= archive.size() ||
        recordsSize + namesSize >= archive.size() - 2U)
    {
        std::cerr << archiveName << " has an invalid directory size\n";
        return false;
    }

    const std::size_t namesOffset = archive.size() - namesSize;
    std::array<bool, REQUIRED_MENU_RESOURCES.size()> found{};
    for (std::size_t i = 0U; i < count; ++i)
    {
        const std::size_t nameOffset = namesOffset + i * AGG_FILENAME_SIZE;
        std::size_t nameLength = 0U;
        while (nameLength < AGG_FILENAME_SIZE && archive[nameOffset + nameLength] != 0U)
        {
            ++nameLength;
        }
        if (nameLength == AGG_FILENAME_SIZE)
        {
            std::cerr << archiveName << " contains a filename without a terminator\n";
            return false;
        }

        const std::string name(reinterpret_cast<const char*>(archive.data() + nameOffset), nameLength);
        const std::size_t recordOffset = 2U + i * recordSize;
        if (readLe32(archive, recordOffset) != calculateAggFilenameHash(name))
        {
            std::cerr << archiveName << " filename hash check failed for " << name << '\n';
            return false;
        }

        const uint32_t dataOffset = readLe32(archive, recordOffset + 4U);
        const uint32_t dataSize = readLe32(archive, recordOffset + 8U);
        if (static_cast<uint64_t>(dataOffset) + dataSize > namesOffset)
        {
            std::cerr << archiveName << " contains an invalid data range for " << name << '\n';
            return false;
        }

        for (std::size_t resourceIndex = 0U; resourceIndex < REQUIRED_MENU_RESOURCES.size(); ++resourceIndex)
        {
            if (name == REQUIRED_MENU_RESOURCES[resourceIndex] && dataSize > 0U)
            {
                found[resourceIndex] = true;
            }
        }
    }

    bool valid = true;
    for (std::size_t i = 0U; i < REQUIRED_MENU_RESOURCES.size(); ++i)
    {
        if (isBaseArchive && !found[i])
        {
            std::cerr << "HEROES2.AGG is missing required menu resource " << REQUIRED_MENU_RESOURCES[i] << '\n';
            valid = false;
        }
    }
    return valid;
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

void createFileSystemInformation(std::vector<uint8_t>& image, const uint32_t additionalAllocatedClusterCount,
                                 const uint32_t nextFreeCluster)
{
    constexpr uint32_t fixedAllocatedClusterCount = 8U;
    const uint32_t dataClusterCount = TOTAL_SECTORS - DATA_FIRST_SECTOR;
    const std::size_t offset = SECTOR_SIZE;
    writeLe32(image, offset, 0x41615252U);
    writeLe32(image, offset + 484U, 0x61417272U);
    writeLe32(image, offset + 488U, dataClusterCount - fixedAllocatedClusterCount - additionalAllocatedClusterCount);
    writeLe32(image, offset + 492U, nextFreeCluster);
    writeLe32(image, offset + 508U, 0xaa550000U);

    const std::size_t backupOffset = 7U * SECTOR_SIZE;
    for (std::size_t i = 0U; i < SECTOR_SIZE; ++i)
    {
        image[backupOffset + i] = image[offset + i];
    }
}

void writeClusterChain(std::vector<uint8_t>& image, uint32_t fatIndex, uint32_t first, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i)
    {
        writeFatEntry(image, fatIndex, first + i, i + 1U < count ? first + i + 1U : 0x0fffffffU);
    }
}

void createAllocationTables(std::vector<uint8_t>& image, const uint32_t resourceClusterCount,
                            const uint32_t baseArchiveClusterCount, const ImportedDirectory& maps, const ImportedDirectory& music,
                            const uint32_t filesDirectoryCluster, const uint32_t saveDirectoryCluster)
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
        for (uint32_t i = 0U; i < resourceClusterCount; ++i)
        {
            const uint32_t cluster = HEROES2_AGG_FILE_CLUSTER + i;
            const bool lastArchiveCluster = i + 1U == baseArchiveClusterCount || i + 1U == resourceClusterCount;
            writeFatEntry(image, fatIndex, cluster, lastArchiveCluster ? 0x0fffffffU : cluster + 1U);
        }
        for (const ImportedDirectory* directory : {&maps, &music})
        {
            writeClusterChain(image, fatIndex, directory->firstCluster, directory->clusterCount);
            for (const ImportedFile& file : directory->files)
            {
                writeClusterChain(image, fatIndex, file.firstCluster, clusterCountForSize(file.contents.size()));
            }
        }
        writeFatEntry(image, fatIndex, filesDirectoryCluster, 0x0fffffffU);
        writeFatEntry(image, fatIndex, saveDirectoryCluster, 0x0fffffffU);
    }
}

void createRootDirectory(std::vector<uint8_t>& image, const ImportedDirectory& maps, const ImportedDirectory& music,
                         const uint32_t filesDirectoryCluster)
{
    const std::size_t rootOffset = clusterOffset(ROOT_CLUSTER);
    writeDirectoryEntry(image, rootOffset, "HEROES  TXT", 0x20U, TEXT_FILE_FIRST_CLUSTER, TEXT_FILE_SIZE);
    writeDirectoryEntry(image, rootOffset + 32U, "DATA       ", 0x10U, DATA_DIRECTORY_CLUSTER, 0U);
    std::size_t offset = rootOffset + 64U;
    if (maps.firstCluster != 0U)
    {
        writeDirectoryEntry(image, offset, "MAPS       ", 0x10U, maps.firstCluster, 0U);
        offset += 32U;
    }
    if (music.firstCluster != 0U)
    {
        writeDirectoryEntry(image, offset, "MUSIC      ", 0x10U, music.firstCluster, 0U);
        offset += 32U;
    }
    writeDirectoryEntry(image, offset, "FILES      ", 0x10U, filesDirectoryCluster, 0U);
}

void createSaveDirectories(std::vector<uint8_t>& image, const uint32_t filesDirectoryCluster,
                           const uint32_t saveDirectoryCluster)
{
    const std::size_t filesOffset = clusterOffset(filesDirectoryCluster);
    writeDirectoryEntry(image, filesOffset, ".          ", 0x10U, filesDirectoryCluster, 0U);
    writeDirectoryEntry(image, filesOffset + 32U, "..         ", 0x10U, ROOT_CLUSTER, 0U);
    writeDirectoryEntry(image, filesOffset + 64U, "SAVE       ", 0x10U, saveDirectoryCluster, 0U);

    const std::size_t saveOffset = clusterOffset(saveDirectoryCluster);
    writeDirectoryEntry(image, saveOffset, ".          ", 0x10U, saveDirectoryCluster, 0U);
    writeDirectoryEntry(image, saveOffset + 32U, "..         ", 0x10U, filesDirectoryCluster, 0U);
}

void allocateDirectory(ImportedDirectory& directory, uint32_t& nextFreeCluster)
{
    if (directory.files.empty())
    {
        return;
    }
    directory.firstCluster = nextFreeCluster;
    directory.clusterCount = clusterCountForSize((directory.files.size() + 2U) * 32U);
    nextFreeCluster += directory.clusterCount;
    for (ImportedFile& file : directory.files)
    {
        file.firstCluster = nextFreeCluster;
        nextFreeCluster += clusterCountForSize(file.contents.size());
    }
}

void createImportedDirectory(std::vector<uint8_t>& image, const ImportedDirectory& directory)
{
    if (directory.files.empty())
    {
        return;
    }
    const std::size_t directoryOffset = clusterOffset(directory.firstCluster);
    writeDirectoryEntry(image, directoryOffset, ".          ", 0x10U, directory.firstCluster, 0U);
    writeDirectoryEntry(image, directoryOffset + 32U, "..         ", 0x10U, ROOT_CLUSTER, 0U);
    for (std::size_t i = 0U; i < directory.files.size(); ++i)
    {
        const ImportedFile& file = directory.files[i];
        writeDirectoryEntry(image, directoryOffset + (i + 2U) * 32U, file.shortName, 0x20U, file.firstCluster,
                            static_cast<uint32_t>(file.contents.size()));
        writeBytes(image, clusterOffset(file.firstCluster), file.contents);
    }
}

void createDataDirectory(std::vector<uint8_t>& image, const uint32_t syntheticAggSize, const uint32_t heroes2AggSize,
                         const uint32_t heroes2xAggCluster, const uint32_t heroes2xAggSize)
{
    const std::size_t directoryOffset = clusterOffset(DATA_DIRECTORY_CLUSTER);
    writeDirectoryEntry(image, directoryOffset, ".          ", 0x10U, DATA_DIRECTORY_CLUSTER, 0U);
    writeDirectoryEntry(image, directoryOffset + 32U, "..         ", 0x10U, ROOT_CLUSTER, 0U);
    writeDirectoryEntry(image, directoryOffset + 64U, "TEST    AGG", 0x20U, AGG_FILE_CLUSTER, syntheticAggSize);
    for (std::size_t deletedEntryOffset = directoryOffset + 96U; deletedEntryOffset < directoryOffset + 448U;
         deletedEntryOffset += 32U)
    {
        image[deletedEntryOffset] = 0xe5U;
    }
    writeLongNameEntries(image, directoryOffset + 448U, LONG_AGG_FILE_NAME, LONG_AGG_SHORT_NAME);

    const std::size_t secondDirectoryOffset = clusterOffset(DATA_DIRECTORY_SECOND_CLUSTER);
    writeDirectoryEntry(image, secondDirectoryOffset, LONG_AGG_SHORT_NAME, 0x20U, LONG_NAME_AGG_FILE_CLUSTER,
                        syntheticAggSize);
    writeDirectoryEntry(image, secondDirectoryOffset + 32U, "HEROES2 AGG", 0x20U, HEROES2_AGG_FILE_CLUSTER,
                        heroes2AggSize);
    if (heroes2xAggSize != 0U)
    {
        writeDirectoryEntry(image, secondDirectoryOffset + 64U, "HEROES2XAGG", 0x20U, heroes2xAggCluster,
                            heroes2xAggSize);
    }
}

void createTextFile(std::vector<uint8_t>& image)
{
    const std::size_t fileOffset = clusterOffset(TEXT_FILE_FIRST_CLUSTER);
    for (std::size_t i = 0U; i < TEXT_FILE_SIZE; ++i)
    {
        image[fileOffset + i] = static_cast<uint8_t>(TEXT_FILE_PATTERN[i % TEXT_FILE_PATTERN.size()]);
    }
}
} // namespace

bool refreshUserDisk(const char* basePath, const char* userPath, const char* outputPath);

static bool importFile(ImportedDirectory& directory, std::string path)
{
    ImportedFile file;
    file.path = std::move(path);
    if (!makeFatShortName(file.path, directory.files, file.shortName) || !readFile(file.path, file.contents))
    {
        return false;
    }
    directory.files.emplace_back(std::move(file));
    return true;
}

static bool importFilesFromList(ImportedDirectory& directory, const char* listPath)
{
    std::ifstream list(listPath);
    if (!list)
    {
        std::cerr << "Cannot open asset list: " << listPath << '\n';
        return false;
    }
    std::string path;
    while (std::getline(list, path))
    {
        if (!path.empty() && path.back() == '\r')
        {
            path.pop_back();
        }
        if (!path.empty() && !importFile(directory, path))
        {
            return false;
        }
    }
    return list.eof();
}

int main(const int argc, char** const argv)
{
    if (argc == 5 && std::string_view(argv[1]) == "--refresh-user-disk")
    {
        return refreshUserDisk(argv[2], argv[3], argv[4]) ? 0 : 1;
    }
    if (argc < 2)
    {
        std::cerr << "Usage: riscv32-fat32-image-builder <output.img> [--heroes2-agg <HEROES2.AGG>]"
                     " [--heroes2x-agg <HEROES2X.AGG>] [--map <FILE.MP2|FILE.MX2|FILE.H2C|FILE.HXC>]..."
                     " [--music <TRACKNN.PCM>]... [--map-list <file>] [--music-list <file>]\n";
        std::cerr << "       riscv32-fat32-image-builder --refresh-user-disk <base.img> <user.img> <output.img>\n";
        return 1;
    }

    std::string heroes2AggPath;
    std::string heroes2xAggPath;
    ImportedDirectory maps;
    ImportedDirectory music;
    for (int index = 2; index < argc; index += 2)
    {
        if (index + 1 >= argc)
        {
            std::cerr << "Missing value for option: " << argv[index] << '\n';
            return 1;
        }

        const std::string_view option = argv[index];
        if (option == "--heroes2-agg" && heroes2AggPath.empty())
        {
            heroes2AggPath = argv[index + 1];
        }
        else if (option == "--heroes2x-agg" && heroes2xAggPath.empty())
        {
            heroes2xAggPath = argv[index + 1];
        }
        else if (option == "--map" || option == "--music")
        {
            if (!importFile(option == "--map" ? maps : music, argv[index + 1]))
            {
                return 1;
            }
        }
        else if (option == "--map-list" || option == "--music-list")
        {
            if (!importFilesFromList(option == "--map-list" ? maps : music, argv[index + 1]))
            {
                return 1;
            }
        }
        else
        {
            std::cerr << "Unknown or repeated option: " << option << '\n';
            return 1;
        }
    }

    const std::vector<uint8_t> syntheticAgg = createSyntheticAgg();
    std::vector<uint8_t> heroes2Agg = syntheticAgg;
    if (!heroes2AggPath.empty())
    {
        if (!readFile(heroes2AggPath, heroes2Agg) || !validateImportedAgg(heroes2Agg, true))
        {
            return 1;
        }
    }

    const uint32_t heroes2ClusterCount = clusterCountForSize(heroes2Agg.size());
    std::vector<uint8_t> heroes2xAgg;
    if (!heroes2xAggPath.empty() &&
        (!readFile(heroes2xAggPath, heroes2xAgg) || !validateImportedAgg(heroes2xAgg, false)))
    {
        std::cerr << "Cannot import expansion archive: " << heroes2xAggPath << '\n';
        return 1;
    }
    const uint32_t expansionCluster = HEROES2_AGG_FILE_CLUSTER + heroes2ClusterCount;
    const uint32_t resourceClusterCount = heroes2ClusterCount + clusterCountForSize(heroes2xAgg.size());
    uint32_t nextFreeCluster = HEROES2_AGG_FILE_CLUSTER + resourceClusterCount;
    allocateDirectory(maps, nextFreeCluster);
    allocateDirectory(music, nextFreeCluster);
    const uint32_t filesDirectoryCluster = nextFreeCluster++;
    const uint32_t saveDirectoryCluster = nextFreeCluster++;
    const uint32_t additionalAllocatedClusterCount = nextFreeCluster - HEROES2_AGG_FILE_CLUSTER;
    const uint32_t fatEntryCount = static_cast<uint32_t>(FAT_SECTORS * SECTOR_SIZE / 4U);
    const uint32_t dataClusterLimit = TOTAL_SECTORS - DATA_FIRST_SECTOR + 2U;
    const uint32_t clusterLimit = fatEntryCount < dataClusterLimit ? fatEntryCount : dataClusterLimit;
    if (heroes2ClusterCount == 0U || nextFreeCluster > clusterLimit)
    {
        std::cerr << "Imported data is too large for the " << (TOTAL_SECTORS * SECTOR_SIZE / 1024U / 1024U)
                  << " MiB FAT32 image\n";
        return 1;
    }
    std::vector<uint8_t> image(static_cast<std::size_t>(TOTAL_SECTORS) * SECTOR_SIZE, 0U);
    createBootSector(image);
    createFileSystemInformation(image, additionalAllocatedClusterCount, nextFreeCluster);
    createAllocationTables(image, resourceClusterCount, heroes2ClusterCount, maps, music, filesDirectoryCluster, saveDirectoryCluster);
    createRootDirectory(image, maps, music, filesDirectoryCluster);
    createDataDirectory(image, static_cast<uint32_t>(syntheticAgg.size()), static_cast<uint32_t>(heroes2Agg.size()),
                        expansionCluster, static_cast<uint32_t>(heroes2xAgg.size()));
    createImportedDirectory(image, maps);
    createImportedDirectory(image, music);
    createSaveDirectories(image, filesDirectoryCluster, saveDirectoryCluster);
    writeBytes(image, clusterOffset(AGG_FILE_CLUSTER), syntheticAgg);
    writeBytes(image, clusterOffset(LONG_NAME_AGG_FILE_CLUSTER), syntheticAgg);
    writeBytes(image, clusterOffset(HEROES2_AGG_FILE_CLUSTER), heroes2Agg);
    if (!heroes2xAgg.empty())
    {
        writeBytes(image, clusterOffset(expansionCluster), heroes2xAgg);
    }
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

    if (!heroes2AggPath.empty())
    {
        std::cout << "Imported and verified HEROES2.AGG (" << heroes2Agg.size() << " bytes)\n";
        for (const std::string_view resource : REQUIRED_MENU_RESOURCES)
        {
            std::cout << "  " << resource << " OK\n";
        }
    }
    for (const ImportedFile& map : maps.files)
    {
        std::cout << "Imported map " << map.path << " (" << map.contents.size() << " bytes)\n";
    }
    return 0;
}
