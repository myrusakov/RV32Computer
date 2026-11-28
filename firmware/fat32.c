#include "fat32.h"

#include "block_storage.h"

#define FAT32_MIN_CLUSTERS 65525u
#define FAT32_MAX_DATA_CLUSTER 0x0ffffff5u
#define FAT32_END_OF_CHAIN 0x0ffffff8u
#define FAT32_BAD_CLUSTER 0x0ffffff7u
#define FAT32_ATTRIBUTE_VOLUME_ID 0x08u
#define FAT32_ATTRIBUTE_LONG_NAME 0x0fu
#define FAT32_LONG_NAME_LAST_ENTRY 0x40u
#define FAT32_LONG_NAME_SEQUENCE_MASK 0x1fu
#define FAT32_LONG_NAME_CHARACTERS_PER_ENTRY 13u
#define FAT32_MAX_LONG_NAME_ENTRIES 20u

struct Fat32RawDirectoryEntry
{
    uint32_t firstCluster;
    uint32_t size;
    uint8_t attributes;
};

static uint16_t read_le16(const uint8_t* const bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8u);
}

static uint32_t read_le32(const uint8_t* const bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) | ((uint32_t)bytes[2] << 16u) | ((uint32_t)bytes[3] << 24u);
}

static void write_le16(uint8_t* const bytes, const uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8u);
}

static void write_le32(uint8_t* const bytes, const uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8u);
    bytes[2] = (uint8_t)(value >> 16u);
    bytes[3] = (uint8_t)(value >> 24u);
}

static int read_sector(struct Fat32Volume* const volume, const uint32_t sector)
{
    return sector < volume->totalSectors && block_storage_read(sector, 1u, volume->sector);
}

static int write_sector(struct Fat32Volume* const volume, const uint32_t sector)
{
    return sector < volume->totalSectors && block_storage_write(sector, 1u, volume->sector);
}

static int short_name_matches(const uint8_t* const entry, const char shortName[11])
{
    for (uint32_t i = 0u; i < 11u; ++i)
    {
        if (entry[i] != (uint8_t)shortName[i])
        {
            return 0;
        }
    }
    return 1;
}

static int is_path_separator(const char character)
{
    return character == '/' || character == '\\';
}

static char uppercase_ascii(const char character)
{
    if (character >= 'a' && character <= 'z')
    {
        return (char)(character - ('a' - 'A'));
    }
    return character;
}

static int names_equal_case_insensitive(const char* left, const char* right)
{
    while (*left != '\0' && *right != '\0')
    {
        if (uppercase_ascii(*left) != uppercase_ascii(*right))
        {
            return 0;
        }
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static enum Fat32Result parse_path_component(const char** const path, char component[FAT32_MAX_FILENAME_LENGTH + 1u],
                                             int* const isLast)
{
    const char* cursor = *path;
    while (is_path_separator(*cursor))
    {
        ++cursor;
    }
    if (*cursor == '\0')
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    uint32_t length = 0u;
    while (*cursor != '\0' && !is_path_separator(*cursor))
    {
        if (length == FAT32_MAX_FILENAME_LENGTH)
        {
            return FAT32_ERROR_UNSUPPORTED;
        }
        component[length++] = *cursor;
        ++cursor;
    }

    if (length == 0u)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    component[length] = '\0';

    while (is_path_separator(*cursor))
    {
        ++cursor;
    }
    *path = cursor;
    *isLast = *cursor == '\0';
    return FAT32_OK;
}

static uint32_t cluster_first_sector(const struct Fat32Volume* const volume, const uint32_t cluster)
{
    return volume->dataFirstSector + (cluster - 2u) * volume->sectorsPerCluster;
}

static enum Fat32Result next_cluster(struct Fat32Volume* const volume, const uint32_t cluster, uint32_t* const next)
{
    const uint32_t fatOffset = cluster << 2u;
    const uint32_t fatSector = volume->fatFirstSector + (fatOffset >> 9u);
    const uint32_t entryOffset = fatOffset & (FAT32_SECTOR_SIZE - 1u);

    if (volume->fatSectorValid == 0u || volume->cachedFatSector != fatSector)
    {
        if (fatSector >= volume->totalSectors || !block_storage_read(fatSector, 1u, volume->fatSector))
        {
            return FAT32_ERROR_STORAGE;
        }
        volume->cachedFatSector = fatSector;
        volume->fatSectorValid = 1u;
    }

    *next = read_le32(&volume->fatSector[entryOffset]) & 0x0fffffffu;
    return FAT32_OK;
}

static enum Fat32Result find_directory_entry(struct Fat32Volume* const volume, const uint32_t directoryCluster,
                                             const char shortName[11], struct Fat32RawDirectoryEntry* const found)
{
    uint32_t cluster = directoryCluster;
    for (uint32_t visited = 0u; visited < volume->clusterCount; ++visited)
    {
        if (cluster < 2u || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }

        const uint32_t firstSector = cluster_first_sector(volume, cluster);
        for (uint32_t sectorIndex = 0u; sectorIndex < volume->sectorsPerCluster; ++sectorIndex)
        {
            if (!read_sector(volume, firstSector + sectorIndex))
            {
                return FAT32_ERROR_STORAGE;
            }

            for (uint32_t offset = 0u; offset < FAT32_SECTOR_SIZE; offset += 32u)
            {
                const uint8_t* const entry = &volume->sector[offset];
                if (entry[0] == 0u)
                {
                    return FAT32_ERROR_NOT_FOUND;
                }

                const uint8_t attributes = entry[11];
                if (entry[0] == 0xe5u || attributes == FAT32_ATTRIBUTE_LONG_NAME ||
                    (attributes & FAT32_ATTRIBUTE_VOLUME_ID) != 0u)
                {
                    continue;
                }

                if (short_name_matches(entry, shortName))
                {
                    found->firstCluster = ((uint32_t)read_le16(&entry[20]) << 16u) | read_le16(&entry[26]);
                    found->size = read_le32(&entry[28]);
                    found->attributes = attributes;
                    if ((found->size != 0u || (attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0u) &&
                        (found->firstCluster < 2u || found->firstCluster - 2u >= volume->clusterCount))
                    {
                        return FAT32_ERROR_CHAIN;
                    }
                    return FAT32_OK;
                }
            }
        }

        uint32_t next;
        const enum Fat32Result result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (next >= FAT32_END_OF_CHAIN)
        {
            return FAT32_ERROR_NOT_FOUND;
        }
        if (next == FAT32_BAD_CLUSTER)
        {
            return FAT32_ERROR_CHAIN;
        }
        cluster = next;
    }

    return FAT32_ERROR_CHAIN;
}

static void initialize_directory_iterator(struct Fat32DirectoryIterator* const iterator, const uint32_t cluster)
{
    iterator->cluster = cluster;
    iterator->visitedClusters = 0u;
    iterator->sectorIndex = 0u;
    iterator->entryOffset = 0u;
    iterator->finished = 0u;
}

static uint8_t short_name_checksum(const uint8_t* const shortName)
{
    uint8_t checksum = 0u;
    for (uint32_t i = 0u; i < 11u; ++i)
    {
        checksum = (uint8_t)(((checksum & 1u) << 7u) | (checksum >> 1u));
        checksum = (uint8_t)(checksum + shortName[i]);
    }
    return checksum;
}

static char short_name_character(const uint8_t character, const int lowercase)
{
    if (lowercase && character >= (uint8_t)'A' && character <= (uint8_t)'Z')
    {
        return (char)(character + ('a' - 'A'));
    }
    return (char)character;
}

static void format_short_name(const uint8_t* const rawEntry, char output[13])
{
    uint32_t outputLength = 0u;
    uint32_t baseLength = 8u;
    while (baseLength != 0u && rawEntry[baseLength - 1u] == (uint8_t)' ')
    {
        --baseLength;
    }
    const int lowercaseBase = (rawEntry[12] & 0x08u) != 0u;
    for (uint32_t i = 0u; i < baseLength; ++i)
    {
        output[outputLength++] = short_name_character(rawEntry[i], lowercaseBase);
    }

    uint32_t extensionLength = 3u;
    while (extensionLength != 0u && rawEntry[8u + extensionLength - 1u] == (uint8_t)' ')
    {
        --extensionLength;
    }
    if (extensionLength != 0u)
    {
        output[outputLength++] = '.';
        const int lowercaseExtension = (rawEntry[12] & 0x10u) != 0u;
        for (uint32_t i = 0u; i < extensionLength; ++i)
        {
            output[outputLength++] = short_name_character(rawEntry[8u + i], lowercaseExtension);
        }
    }
    output[outputLength] = '\0';
}

static int
decode_long_name(const uint16_t characters[FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY],
                 char output[FAT32_MAX_FILENAME_LENGTH + 1u])
{
    uint32_t inputIndex = 0u;
    uint32_t outputIndex = 0u;
    while (inputIndex < FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY)
    {
        uint32_t codePoint = characters[inputIndex++];
        if (codePoint == 0u || codePoint == 0xffffu)
        {
            break;
        }

        if (codePoint >= 0xd800u && codePoint <= 0xdbffu)
        {
            if (inputIndex == FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY)
            {
                return 0;
            }
            const uint32_t lowSurrogate = characters[inputIndex++];
            if (lowSurrogate < 0xdc00u || lowSurrogate > 0xdfffu)
            {
                return 0;
            }
            codePoint = 0x10000u + ((codePoint - 0xd800u) << 10u) + (lowSurrogate - 0xdc00u);
        }
        else if (codePoint >= 0xdc00u && codePoint <= 0xdfffu)
        {
            return 0;
        }

        uint32_t byteCount;
        if (codePoint < 0x80u)
        {
            byteCount = 1u;
        }
        else if (codePoint < 0x800u)
        {
            byteCount = 2u;
        }
        else if (codePoint < 0x10000u)
        {
            byteCount = 3u;
        }
        else
        {
            byteCount = 4u;
        }
        if (outputIndex + byteCount > FAT32_MAX_FILENAME_LENGTH)
        {
            return 0;
        }

        if (byteCount == 1u)
        {
            output[outputIndex++] = (char)codePoint;
        }
        else if (byteCount == 2u)
        {
            output[outputIndex++] = (char)(0xc0u | (codePoint >> 6u));
            output[outputIndex++] = (char)(0x80u | (codePoint & 0x3fu));
        }
        else if (byteCount == 3u)
        {
            output[outputIndex++] = (char)(0xe0u | (codePoint >> 12u));
            output[outputIndex++] = (char)(0x80u | ((codePoint >> 6u) & 0x3fu));
            output[outputIndex++] = (char)(0x80u | (codePoint & 0x3fu));
        }
        else
        {
            output[outputIndex++] = (char)(0xf0u | (codePoint >> 18u));
            output[outputIndex++] = (char)(0x80u | ((codePoint >> 12u) & 0x3fu));
            output[outputIndex++] = (char)(0x80u | ((codePoint >> 6u) & 0x3fu));
            output[outputIndex++] = (char)(0x80u | (codePoint & 0x3fu));
        }
    }

    output[outputIndex] = '\0';
    return outputIndex != 0u;
}

static void
copy_long_name_characters(const uint8_t* const rawEntry, const uint32_t sequence,
                          uint16_t characters[FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY])
{
    static const uint8_t offsets[FAT32_LONG_NAME_CHARACTERS_PER_ENTRY] = {1u,  3u,  5u,  7u,  9u,  14u, 16u,
                                                                          18u, 20u, 22u, 24u, 28u, 30u};
    const uint32_t destinationOffset = (sequence - 1u) * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY;
    for (uint32_t i = 0u; i < FAT32_LONG_NAME_CHARACTERS_PER_ENTRY; ++i)
    {
        characters[destinationOffset + i] = read_le16(&rawEntry[offsets[i]]);
    }
}

enum Fat32Result fat32_read_directory(struct Fat32Volume* const volume, struct Fat32DirectoryIterator* const iterator,
                                      struct Fat32DirectoryEntry* const entry)
{
    if (volume == 0 || iterator == 0 || entry == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    if (iterator->finished != 0u)
    {
        return FAT32_ERROR_NOT_FOUND;
    }

    uint16_t longNameCharacters[FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY];
    uint8_t longNameChecksum = 0u;
    uint32_t expectedSequence = 0u;
    int longNameValid = 0;

    for (;;)
    {
        if (iterator->cluster < 2u || iterator->cluster - 2u >= volume->clusterCount ||
            iterator->visitedClusters >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }

        if (iterator->sectorIndex >= volume->sectorsPerCluster)
        {
            uint32_t next;
            const enum Fat32Result result = next_cluster(volume, iterator->cluster, &next);
            if (result != FAT32_OK)
            {
                return result;
            }
            if (next >= FAT32_END_OF_CHAIN)
            {
                iterator->finished = 1u;
                return FAT32_ERROR_NOT_FOUND;
            }
            if (next == FAT32_BAD_CLUSTER)
            {
                return FAT32_ERROR_CHAIN;
            }
            iterator->cluster = next;
            ++iterator->visitedClusters;
            iterator->sectorIndex = 0u;
            iterator->entryOffset = 0u;
        }

        const uint32_t sector = cluster_first_sector(volume, iterator->cluster) + iterator->sectorIndex;
        if (!read_sector(volume, sector))
        {
            return FAT32_ERROR_STORAGE;
        }

        while (iterator->entryOffset < FAT32_SECTOR_SIZE)
        {
            const uint8_t* const rawEntry = &volume->sector[iterator->entryOffset];
            iterator->entryOffset += 32u;
            if (rawEntry[0] == 0u)
            {
                iterator->finished = 1u;
                return FAT32_ERROR_NOT_FOUND;
            }
            if (rawEntry[0] == 0xe5u)
            {
                longNameValid = 0;
                continue;
            }

            const uint8_t attributes = rawEntry[11];
            if (attributes == FAT32_ATTRIBUTE_LONG_NAME)
            {
                const uint32_t sequence = rawEntry[0] & FAT32_LONG_NAME_SEQUENCE_MASK;
                if ((rawEntry[0] & FAT32_LONG_NAME_LAST_ENTRY) != 0u)
                {
                    longNameValid = sequence != 0u && sequence <= FAT32_MAX_LONG_NAME_ENTRIES && rawEntry[12] == 0u &&
                                    read_le16(&rawEntry[26]) == 0u;
                    expectedSequence = sequence;
                    longNameChecksum = rawEntry[13];
                    for (uint32_t i = 0u; i < FAT32_MAX_LONG_NAME_ENTRIES * FAT32_LONG_NAME_CHARACTERS_PER_ENTRY; ++i)
                    {
                        longNameCharacters[i] = 0xffffu;
                    }
                }

                if (!longNameValid || sequence != expectedSequence || rawEntry[13] != longNameChecksum ||
                    rawEntry[12] != 0u || read_le16(&rawEntry[26]) != 0u)
                {
                    longNameValid = 0;
                    continue;
                }
                copy_long_name_characters(rawEntry, sequence, longNameCharacters);
                --expectedSequence;
                continue;
            }

            if ((attributes & FAT32_ATTRIBUTE_VOLUME_ID) != 0u)
            {
                longNameValid = 0;
                continue;
            }

            format_short_name(rawEntry, entry->shortName);
            if (longNameValid && expectedSequence == 0u && short_name_checksum(rawEntry) == longNameChecksum &&
                decode_long_name(longNameCharacters, entry->name))
            {
                // The decoded long name is already stored in entry->name.
            }
            else
            {
                uint32_t i = 0u;
                do
                {
                    entry->name[i] = entry->shortName[i];
                } while (entry->shortName[i++] != '\0');
            }
            longNameValid = 0;

            if ((entry->shortName[0] == '.' && entry->shortName[1] == '\0') ||
                (entry->shortName[0] == '.' && entry->shortName[1] == '.' && entry->shortName[2] == '\0'))
            {
                continue;
            }

            entry->firstCluster = ((uint32_t)read_le16(&rawEntry[20]) << 16u) | read_le16(&rawEntry[26]);
            entry->size = read_le32(&rawEntry[28]);
            entry->attributes = attributes;
            if ((entry->size != 0u || (attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0u) &&
                (entry->firstCluster < 2u || entry->firstCluster - 2u >= volume->clusterCount))
            {
                return FAT32_ERROR_CHAIN;
            }
            return FAT32_OK;
        }

        ++iterator->sectorIndex;
        iterator->entryOffset = 0u;
    }
}

static enum Fat32Result find_named_directory_entry(struct Fat32Volume* const volume, const uint32_t directoryCluster,
                                                   const char* const name, struct Fat32DirectoryEntry* const entry)
{
    struct Fat32DirectoryIterator iterator;
    initialize_directory_iterator(&iterator, directoryCluster);
    for (;;)
    {
        const enum Fat32Result result = fat32_read_directory(volume, &iterator, entry);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (names_equal_case_insensitive(name, entry->name) || names_equal_case_insensitive(name, entry->shortName))
        {
            return FAT32_OK;
        }
    }
}

enum Fat32Result fat32_mount(struct Fat32Volume* const volume)
{
    if (volume == 0 || !block_storage_is_present())
    {
        return FAT32_ERROR_STORAGE;
    }

    volume->fatSectorValid = 0u;
    volume->totalSectors = block_storage_sector_count();
    if (!read_sector(volume, 0u))
    {
        return FAT32_ERROR_STORAGE;
    }

    if (volume->sector[510] != 0x55u || volume->sector[511] != 0xaau || read_le16(&volume->sector[11]) != 512u)
    {
        return FAT32_ERROR_BOOT_SECTOR;
    }

    const uint8_t sectorsPerCluster = volume->sector[13];
    const uint16_t reservedSectors = read_le16(&volume->sector[14]);
    const uint8_t fatCount = volume->sector[16];
    const uint16_t rootEntryCount = read_le16(&volume->sector[17]);
    const uint16_t totalSectors16 = read_le16(&volume->sector[19]);
    const uint16_t fatSectors16 = read_le16(&volume->sector[22]);
    const uint32_t totalSectors = totalSectors16 != 0u ? totalSectors16 : read_le32(&volume->sector[32]);
    const uint32_t fatSectors = read_le32(&volume->sector[36]);
    const uint32_t rootCluster = read_le32(&volume->sector[44]);

    uint8_t sectorsPerClusterShift = 0u;
    uint8_t shiftedSectorsPerCluster = sectorsPerCluster;
    while (shiftedSectorsPerCluster > 1u && (shiftedSectorsPerCluster & 1u) == 0u)
    {
        shiftedSectorsPerCluster >>= 1u;
        ++sectorsPerClusterShift;
    }

    if (sectorsPerCluster == 0u || shiftedSectorsPerCluster != 1u || reservedSectors == 0u || fatCount == 0u ||
        rootEntryCount != 0u || fatSectors16 != 0u || fatSectors == 0u || rootCluster < 2u ||
        totalSectors > block_storage_sector_count())
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    uint32_t dataFirstSector = reservedSectors;
    if (dataFirstSector >= totalSectors)
    {
        return FAT32_ERROR_BOOT_SECTOR;
    }
    for (uint32_t fatIndex = 0u; fatIndex < fatCount; ++fatIndex)
    {
        if (fatSectors >= totalSectors - dataFirstSector)
        {
            return FAT32_ERROR_BOOT_SECTOR;
        }
        dataFirstSector += fatSectors;
    }

    const uint32_t clusterCount = (totalSectors - dataFirstSector) >> sectorsPerClusterShift;
    const uint32_t requiredFatSectors = (clusterCount + 2u + 127u) >> 7u;
    if (clusterCount < FAT32_MIN_CLUSTERS || clusterCount >= FAT32_MAX_DATA_CLUSTER ||
        fatSectors < requiredFatSectors || rootCluster - 2u >= clusterCount)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    volume->totalSectors = totalSectors;
    volume->fatFirstSector = reservedSectors;
    volume->fatSectors = fatSectors;
    volume->dataFirstSector = dataFirstSector;
    volume->clusterCount = clusterCount;
    volume->rootCluster = rootCluster;
    volume->nextFreeCluster = 2u;
    volume->sectorsPerCluster = sectorsPerCluster;
    volume->fatCount = fatCount;
    const uint16_t informationSector = read_le16(&volume->sector[48]);
    if (informationSector != 0u && informationSector < reservedSectors && read_sector(volume, informationSector) &&
        read_le32(&volume->sector[0]) == 0x41615252u && read_le32(&volume->sector[484]) == 0x61417272u)
    {
        const uint32_t hintedCluster = read_le32(&volume->sector[492]);
        if (hintedCluster >= 2u && hintedCluster - 2u < clusterCount)
        {
            volume->nextFreeCluster = hintedCluster;
        }
    }
    return FAT32_OK;
}

enum Fat32Result fat32_open_root(struct Fat32Volume* const volume, const char shortName[11],
                                 struct Fat32File* const file)
{
    if (volume == 0 || shortName == 0 || file == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    struct Fat32RawDirectoryEntry entry;
    const enum Fat32Result result = find_directory_entry(volume, volume->rootCluster, shortName, &entry);
    if (result != FAT32_OK)
    {
        return result;
    }
    if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0u)
    {
        return FAT32_ERROR_NOT_FOUND;
    }
    file->firstCluster = entry.firstCluster;
    file->size = entry.size;
    file->cachedCluster = entry.firstCluster;
    file->cachedClusterIndex = 0u;
    return FAT32_OK;
}

static int make_short_name(const char* const name, uint8_t output[11])
{
    uint32_t baseLength = 0u;
    uint32_t extensionLength = 0u;
    int extension = 0;
    for (uint32_t i = 0u; i < 11u; ++i)
    {
        output[i] = ' ';
    }

    for (const char* cursor = name; *cursor != '\0'; ++cursor)
    {
        char character = *cursor;
        if (character == '.')
        {
            if (extension || baseLength == 0u)
            {
                return 0;
            }
            extension = 1;
            continue;
        }
        character = uppercase_ascii(character);
        if (character <= ' ' || character == '"' || character == '*' || character == '+' || character == ',' ||
            character == '/' || character == ':' || character == ';' || character == '<' || character == '=' ||
            character == '>' || character == '?' || character == '[' || character == '\\' || character == ']' ||
            character == '|')
        {
            return 0;
        }
        if (!extension)
        {
            if (baseLength == 8u)
            {
                return 0;
            }
            output[baseLength++] = (uint8_t)character;
        }
        else
        {
            if (extensionLength == 3u)
            {
                return 0;
            }
            output[8u + extensionLength++] = (uint8_t)character;
        }
    }
    return baseLength != 0u;
}

static enum Fat32Result set_fat_entry(struct Fat32Volume* const volume, const uint32_t cluster, const uint32_t value)
{
    const uint32_t fatOffset = cluster << 2u;
    const uint32_t sectorIndex = fatOffset >> 9u;
    const uint32_t entryOffset = fatOffset & (FAT32_SECTOR_SIZE - 1u);
    if (sectorIndex >= volume->fatSectors)
    {
        return FAT32_ERROR_CHAIN;
    }

    for (uint32_t fat = 0u; fat < volume->fatCount; ++fat)
    {
        const uint32_t sector = volume->fatFirstSector + fat * volume->fatSectors + sectorIndex;
        if (!read_sector(volume, sector))
        {
            return FAT32_ERROR_STORAGE;
        }
        const uint32_t oldValue = read_le32(&volume->sector[entryOffset]);
        write_le32(&volume->sector[entryOffset], (oldValue & 0xf0000000u) | (value & 0x0fffffffu));
        if (!write_sector(volume, sector))
        {
            return FAT32_ERROR_STORAGE;
        }
    }
    volume->fatSectorValid = 0u;
    return FAT32_OK;
}

static enum Fat32Result allocate_cluster(struct Fat32Volume* const volume, uint32_t* const allocated)
{
    uint32_t cluster = volume->nextFreeCluster;
    if (cluster < 2u || cluster - 2u >= volume->clusterCount)
    {
        cluster = 2u;
    }
    for (uint32_t checked = 0u; checked < volume->clusterCount; ++checked)
    {
        uint32_t value = 0u;
        enum Fat32Result result = next_cluster(volume, cluster, &value);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (value != 0u)
        {
            ++cluster;
            if (cluster - 2u >= volume->clusterCount)
            {
                cluster = 2u;
            }
            continue;
        }

        result = set_fat_entry(volume, cluster, 0x0fffffffu);
        if (result != FAT32_OK)
        {
            return result;
        }
        for (uint32_t i = 0u; i < FAT32_SECTOR_SIZE; ++i)
        {
            volume->sector[i] = 0u;
        }
        const uint32_t firstSector = cluster_first_sector(volume, cluster);
        for (uint32_t sector = 0u; sector < volume->sectorsPerCluster; ++sector)
        {
            if (!write_sector(volume, firstSector + sector))
            {
                return FAT32_ERROR_STORAGE;
            }
        }
        *allocated = cluster;
        volume->nextFreeCluster = cluster + 1u;
        return FAT32_OK;
    }
    return FAT32_ERROR_NO_SPACE;
}

static enum Fat32Result free_cluster_chain(struct Fat32Volume* const volume, uint32_t cluster)
{
    for (uint32_t visited = 0u; cluster >= 2u && cluster < FAT32_END_OF_CHAIN; ++visited)
    {
        if (visited >= volume->clusterCount || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }
        uint32_t next = 0u;
        enum Fat32Result result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        result = set_fat_entry(volume, cluster, 0u);
        if (result != FAT32_OK)
        {
            return result;
        }
        cluster = next;
    }
    return FAT32_OK;
}

static enum Fat32Result update_file_entry(struct Fat32Volume* const volume, const struct Fat32File* const file)
{
    if (!read_sector(volume, file->directorySector))
    {
        return FAT32_ERROR_STORAGE;
    }
    uint8_t* const entry = &volume->sector[file->directoryOffset];
    write_le16(&entry[20], (uint16_t)(file->firstCluster >> 16u));
    write_le16(&entry[26], (uint16_t)file->firstCluster);
    write_le32(&entry[28], file->size);
    return write_sector(volume, file->directorySector) ? FAT32_OK : FAT32_ERROR_STORAGE;
}

static enum Fat32Result find_short_entry_slot(struct Fat32Volume* const volume, const uint32_t directoryCluster,
                                              const uint8_t shortName[11], const int allowExtend, uint32_t* const sectorFound,
                                              uint16_t* const offsetFound, int* const exists)
{
    uint32_t freeSector = 0u;
    uint16_t freeOffset = 0u;
    int hasFreeEntry = 0;
    uint32_t cluster = directoryCluster;
    for (uint32_t visited = 0u; visited < volume->clusterCount; ++visited)
    {
        if (cluster < 2u || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }
        const uint32_t firstSector = cluster_first_sector(volume, cluster);
        for (uint32_t sectorIndex = 0u; sectorIndex < volume->sectorsPerCluster; ++sectorIndex)
        {
            const uint32_t sector = firstSector + sectorIndex;
            if (!read_sector(volume, sector))
            {
                return FAT32_ERROR_STORAGE;
            }
            for (uint16_t offset = 0u; offset < FAT32_SECTOR_SIZE; offset += 32u)
            {
                const uint8_t* const entry = &volume->sector[offset];
                if (entry[0] == 0u || entry[0] == 0xe5u)
                {
                    if (!hasFreeEntry)
                    {
                        freeSector = sector;
                        freeOffset = offset;
                        hasFreeEntry = 1;
                    }
                    if (entry[0] == 0u)
                    {
                        *sectorFound = freeSector;
                        *offsetFound = freeOffset;
                        *exists = 0;
                        return FAT32_OK;
                    }
                    continue;
                }
                if (entry[11] != FAT32_ATTRIBUTE_LONG_NAME && short_name_matches(entry, (const char*)shortName))
                {
                    *sectorFound = sector;
                    *offsetFound = offset;
                    *exists = 1;
                    return FAT32_OK;
                }
            }
        }
        uint32_t next = 0u;
        const enum Fat32Result result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (next >= FAT32_END_OF_CHAIN)
        {
            if (hasFreeEntry)
            {
                *sectorFound = freeSector;
                *offsetFound = freeOffset;
                *exists = 0;
                return FAT32_OK;
            }
            if (!allowExtend)
            {
                return FAT32_ERROR_NOT_FOUND;
            }
            uint32_t extension = 0u;
            enum Fat32Result extensionResult = allocate_cluster(volume, &extension);
            if (extensionResult != FAT32_OK)
            {
                return extensionResult;
            }
            extensionResult = set_fat_entry(volume, cluster, extension);
            if (extensionResult != FAT32_OK)
            {
                return extensionResult;
            }
            *sectorFound = cluster_first_sector(volume, extension);
            *offsetFound = 0u;
            *exists = 0;
            return FAT32_OK;
        }
        cluster = next;
    }
    return FAT32_ERROR_CHAIN;
}

enum Fat32Result fat32_open_path_mode(struct Fat32Volume* const volume, const char* path, const int create,
                                      const int truncate, struct Fat32File* const file)
{
    if (volume == 0 || path == 0 || file == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    uint32_t directoryCluster = volume->rootCluster;
    char component[FAT32_MAX_FILENAME_LENGTH + 1u];
    for (;;)
    {
        int isLast = 0;
        enum Fat32Result result = parse_path_component(&path, component, &isLast);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (isLast)
        {
            break;
        }

        struct Fat32DirectoryEntry entry;
        result = find_named_directory_entry(volume, directoryCluster, component, &entry);
        if (result != FAT32_OK || (entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) == 0u)
        {
            return FAT32_ERROR_NOT_FOUND;
        }
        directoryCluster = entry.firstCluster;
    }

    uint8_t shortName[11];
    if (!make_short_name(component, shortName))
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    uint32_t directorySector = 0u;
    uint16_t directoryOffset = 0u;
    int exists = 0;
    enum Fat32Result result =
        find_short_entry_slot(volume, directoryCluster, shortName, create, &directorySector, &directoryOffset, &exists);
    if (result != FAT32_OK)
    {
        return result;
    }
    if (!exists && !create)
    {
        return FAT32_ERROR_NOT_FOUND;
    }
    if (!read_sector(volume, directorySector))
    {
        return FAT32_ERROR_STORAGE;
    }

    uint8_t* const entry = &volume->sector[directoryOffset];
    if (!exists)
    {
        for (uint32_t i = 0u; i < 32u; ++i)
        {
            entry[i] = 0u;
        }
        for (uint32_t i = 0u; i < 11u; ++i)
        {
            entry[i] = shortName[i];
        }
        entry[11] = 0x20u;
        if (!write_sector(volume, directorySector))
        {
            return FAT32_ERROR_STORAGE;
        }
    }
    else if ((entry[11] & FAT32_ATTRIBUTE_DIRECTORY) != 0u)
    {
        return FAT32_ERROR_NOT_FOUND;
    }

    file->firstCluster = ((uint32_t)read_le16(&entry[20]) << 16u) | read_le16(&entry[26]);
    file->size = read_le32(&entry[28]);
    file->cachedCluster = file->firstCluster;
    file->cachedClusterIndex = 0u;
    file->directorySector = directorySector;
    file->directoryOffset = directoryOffset;

    if (truncate && file->firstCluster >= 2u)
    {
        const uint32_t oldFirstCluster = file->firstCluster;
        file->firstCluster = 0u;
        file->size = 0u;
        file->cachedCluster = 0u;
        result = update_file_entry(volume, file);
        if (result != FAT32_OK)
        {
            return result;
        }
        return free_cluster_chain(volume, oldFirstCluster);
    }
    if (truncate)
    {
        file->size = 0u;
        return update_file_entry(volume, file);
    }
    return FAT32_OK;
}

static enum Fat32Result resolve_parent_directory(struct Fat32Volume* const volume, const char* path,
                                                 uint32_t* const directoryCluster, uint8_t shortName[11])
{
    uint32_t currentDirectory = volume->rootCluster;
    for (;;)
    {
        char component[FAT32_MAX_FILENAME_LENGTH + 1u];
        int isLast = 0;
        enum Fat32Result result = parse_path_component(&path, component, &isLast);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (isLast)
        {
            if (!make_short_name(component, shortName))
            {
                return FAT32_ERROR_UNSUPPORTED;
            }
            *directoryCluster = currentDirectory;
            return FAT32_OK;
        }

        struct Fat32DirectoryEntry entry;
        result = find_named_directory_entry(volume, currentDirectory, component, &entry);
        if (result != FAT32_OK || (entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) == 0u)
        {
            return FAT32_ERROR_NOT_FOUND;
        }
        currentDirectory = entry.firstCluster;
    }
}

enum Fat32Result fat32_replace_path(struct Fat32Volume* const volume, const char* const sourcePath,
                                    const char* const destinationPath)
{
    if (volume == 0 || sourcePath == 0 || destinationPath == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    uint32_t sourceDirectory = 0u;
    uint32_t destinationDirectory = 0u;
    uint8_t sourceName[11];
    uint8_t destinationName[11];
    enum Fat32Result result = resolve_parent_directory(volume, sourcePath, &sourceDirectory, sourceName);
    if (result != FAT32_OK)
    {
        return result;
    }
    result = resolve_parent_directory(volume, destinationPath, &destinationDirectory, destinationName);
    if (result != FAT32_OK)
    {
        return result;
    }
    if (sourceDirectory != destinationDirectory)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    int sameName = 1;
    for (uint32_t i = 0u; i < 11u; ++i)
    {
        if (sourceName[i] != destinationName[i])
        {
            sameName = 0;
            break;
        }
    }
    if (sameName)
    {
        return FAT32_OK;
    }

    uint32_t sourceSector = 0u;
    uint16_t sourceOffset = 0u;
    int sourceExists = 0;
    result = find_short_entry_slot(volume, sourceDirectory, sourceName, 0, &sourceSector, &sourceOffset, &sourceExists);
    if (result != FAT32_OK || !sourceExists)
    {
        return result == FAT32_OK ? FAT32_ERROR_NOT_FOUND : result;
    }

    if (!read_sector(volume, sourceSector))
    {
        return FAT32_ERROR_STORAGE;
    }
    uint8_t replacementEntry[32];
    for (uint32_t i = 0u; i < 32u; ++i)
    {
        replacementEntry[i] = volume->sector[sourceOffset + i];
    }
    if ((replacementEntry[11] & FAT32_ATTRIBUTE_DIRECTORY) != 0u)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    const uint32_t replacementFirstCluster =
        ((uint32_t)read_le16(&replacementEntry[20]) << 16u) | read_le16(&replacementEntry[26]);

    uint32_t destinationSector = 0u;
    uint16_t destinationOffset = 0u;
    int destinationExists = 0;
    result = find_short_entry_slot(volume, destinationDirectory, destinationName, 0, &destinationSector,
                                   &destinationOffset, &destinationExists);
    if (result != FAT32_OK && result != FAT32_ERROR_NOT_FOUND)
    {
        return result;
    }
    if (!destinationExists)
    {
        if (!read_sector(volume, sourceSector))
        {
            return FAT32_ERROR_STORAGE;
        }
        for (uint32_t i = 0u; i < 11u; ++i)
        {
            volume->sector[sourceOffset + i] = destinationName[i];
        }
        return write_sector(volume, sourceSector) ? FAT32_OK : FAT32_ERROR_STORAGE;
    }

    uint32_t oldDestinationFirstCluster = 0u;
    if (!read_sector(volume, destinationSector))
    {
        return FAT32_ERROR_STORAGE;
    }
    const uint8_t* const oldEntry = &volume->sector[destinationOffset];
    if ((oldEntry[11] & FAT32_ATTRIBUTE_DIRECTORY) != 0u)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    oldDestinationFirstCluster = ((uint32_t)read_le16(&oldEntry[20]) << 16u) | read_le16(&oldEntry[26]);

    if (sourceSector == destinationSector)
    {
        for (uint32_t i = 0u; i < 32u; ++i)
        {
            volume->sector[destinationOffset + i] = replacementEntry[i];
        }
        for (uint32_t i = 0u; i < 11u; ++i)
        {
            volume->sector[destinationOffset + i] = destinationName[i];
        }
        volume->sector[sourceOffset] = 0xe5u;
        if (!write_sector(volume, destinationSector))
        {
            return FAT32_ERROR_STORAGE;
        }
    }
    else
    {
        for (uint32_t i = 0u; i < 32u; ++i)
        {
            volume->sector[destinationOffset + i] = replacementEntry[i];
        }
        for (uint32_t i = 0u; i < 11u; ++i)
        {
            volume->sector[destinationOffset + i] = destinationName[i];
        }
        if (!write_sector(volume, destinationSector))
        {
            return FAT32_ERROR_STORAGE;
        }

        if (!read_sector(volume, sourceSector))
        {
            return FAT32_ERROR_STORAGE;
        }
        volume->sector[sourceOffset] = 0xe5u;
        if (!write_sector(volume, sourceSector))
        {
            return FAT32_ERROR_STORAGE;
        }
    }

    if (oldDestinationFirstCluster >= 2u && oldDestinationFirstCluster != replacementFirstCluster)
    {
        return free_cluster_chain(volume, oldDestinationFirstCluster);
    }
    return FAT32_OK;
}

enum Fat32Result fat32_open_path(struct Fat32Volume* const volume, const char* path, struct Fat32File* const file)
{
    if (volume == 0 || path == 0 || file == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    uint32_t directoryCluster = volume->rootCluster;
    for (;;)
    {
        char component[FAT32_MAX_FILENAME_LENGTH + 1u];
        int isLast = 0;
        enum Fat32Result result = parse_path_component(&path, component, &isLast);
        if (result != FAT32_OK)
        {
            return result;
        }

        struct Fat32DirectoryEntry entry;
        result = find_named_directory_entry(volume, directoryCluster, component, &entry);
        if (result != FAT32_OK)
        {
            return result;
        }

        if (isLast)
        {
            if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0u)
            {
                return FAT32_ERROR_NOT_FOUND;
            }
            file->firstCluster = entry.firstCluster;
            file->size = entry.size;
            file->cachedCluster = entry.firstCluster;
            file->cachedClusterIndex = 0u;
            file->directorySector = 0u;
            file->directoryOffset = 0u;
            return FAT32_OK;
        }

        if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) == 0u)
        {
            return FAT32_ERROR_NOT_FOUND;
        }
        directoryCluster = entry.firstCluster;
    }
}

enum Fat32Result fat32_open_directory(struct Fat32Volume* const volume, const char* path,
                                      struct Fat32DirectoryIterator* const iterator)
{
    if (volume == 0 || path == 0 || iterator == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

    while (is_path_separator(*path))
    {
        ++path;
    }
    if (*path == '\0')
    {
        initialize_directory_iterator(iterator, volume->rootCluster);
        return FAT32_OK;
    }

    uint32_t directoryCluster = volume->rootCluster;
    for (;;)
    {
        char component[FAT32_MAX_FILENAME_LENGTH + 1u];
        int isLast = 0;
        enum Fat32Result result = parse_path_component(&path, component, &isLast);
        if (result != FAT32_OK)
        {
            return result;
        }

        struct Fat32DirectoryEntry entry;
        result = find_named_directory_entry(volume, directoryCluster, component, &entry);
        if (result != FAT32_OK)
        {
            return result;
        }
        if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) == 0u)
        {
            return FAT32_ERROR_NOT_FOUND;
        }

        directoryCluster = entry.firstCluster;
        if (isLast)
        {
            initialize_directory_iterator(iterator, directoryCluster);
            return FAT32_OK;
        }
    }
}

enum Fat32Result fat32_read_at(struct Fat32Volume* const volume, struct Fat32File* const file, const uint32_t offset,
                               uint8_t* const destination, const uint32_t count, uint32_t* const bytesRead)
{
    if (volume == 0 || file == 0 || bytesRead == 0 || (destination == 0 && count != 0u))
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    *bytesRead = 0u;
    if (offset >= file->size || count == 0u)
    {
        return FAT32_OK;
    }

    const uint32_t available = file->size - offset;
    const uint32_t requested = count < available ? count : available;
    uint32_t sectorsPerCluster = volume->sectorsPerCluster;
    uint32_t clusterShift = 9u;
    while (sectorsPerCluster > 1u)
    {
        sectorsPerCluster >>= 1u;
        ++clusterShift;
    }
    const uint32_t clusterSize = 1u << clusterShift;
    uint32_t cluster = file->firstCluster;
    uint32_t clusterIndex = 0u;
    const uint32_t targetClusterIndex = offset >> clusterShift;
    if (file->cachedCluster >= 2u && file->cachedClusterIndex <= targetClusterIndex)
    {
        cluster = file->cachedCluster;
        clusterIndex = file->cachedClusterIndex;
    }

    uint32_t clustersToSkip = targetClusterIndex - clusterIndex;
    for (uint32_t visited = 0u; clustersToSkip != 0u; ++visited)
    {
        if (visited >= volume->clusterCount || cluster < 2u || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }
        uint32_t next;
        const enum Fat32Result result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (next >= FAT32_END_OF_CHAIN || next == FAT32_BAD_CLUSTER)
        {
            return FAT32_ERROR_CHAIN;
        }
        cluster = next;
        ++clusterIndex;
        --clustersToSkip;
    }
    file->cachedCluster = cluster;
    file->cachedClusterIndex = clusterIndex;

    uint32_t clusterOffset = offset & (clusterSize - 1u);
    while (*bytesRead != requested)
    {
        if (cluster < 2u || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }

        uint32_t sectorIndex = clusterOffset >> 9u;
        uint32_t sectorOffset = clusterOffset & (FAT32_SECTOR_SIZE - 1u);
        const uint32_t firstSector = cluster_first_sector(volume, cluster);
        while (sectorIndex < volume->sectorsPerCluster && *bytesRead != requested)
        {
            if (!read_sector(volume, firstSector + sectorIndex))
            {
                return FAT32_ERROR_STORAGE;
            }

            const uint32_t sectorAvailable = FAT32_SECTOR_SIZE - sectorOffset;
            const uint32_t remaining = requested - *bytesRead;
            const uint32_t copyCount = remaining < sectorAvailable ? remaining : sectorAvailable;
            for (uint32_t i = 0u; i < copyCount; ++i)
            {
                destination[*bytesRead + i] = volume->sector[sectorOffset + i];
            }
            *bytesRead += copyCount;
            ++sectorIndex;
            sectorOffset = 0u;
        }

        if (*bytesRead == requested)
        {
            return FAT32_OK;
        }

        uint32_t next;
        const enum Fat32Result result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (next >= FAT32_END_OF_CHAIN || next == FAT32_BAD_CLUSTER)
        {
            return FAT32_ERROR_CHAIN;
        }
        cluster = next;
        ++clusterIndex;
        file->cachedCluster = cluster;
        file->cachedClusterIndex = clusterIndex;
        clusterOffset = 0u;
    }

    return FAT32_OK;
}

static enum Fat32Result get_or_allocate_file_cluster(struct Fat32Volume* const volume, struct Fat32File* const file,
                                                     const uint32_t targetIndex, uint32_t* const clusterFound)
{
    uint32_t cluster = file->firstCluster;
    uint32_t index = 0u;
    enum Fat32Result result;
    if (cluster < 2u)
    {
        result = allocate_cluster(volume, &cluster);
        if (result != FAT32_OK)
        {
            return result;
        }
        file->firstCluster = cluster;
        file->cachedCluster = cluster;
        file->cachedClusterIndex = 0u;
        result = update_file_entry(volume, file);
        if (result != FAT32_OK)
        {
            return result;
        }
    }
    else if (file->cachedCluster >= 2u && file->cachedClusterIndex <= targetIndex)
    {
        cluster = file->cachedCluster;
        index = file->cachedClusterIndex;
    }

    while (index < targetIndex)
    {
        uint32_t next = 0u;
        result = next_cluster(volume, cluster, &next);
        if (result != FAT32_OK)
        {
            return result;
        }
        if (next >= FAT32_END_OF_CHAIN)
        {
            result = allocate_cluster(volume, &next);
            if (result != FAT32_OK)
            {
                return result;
            }
            result = set_fat_entry(volume, cluster, next);
            if (result != FAT32_OK)
            {
                return result;
            }
        }
        else if (next == FAT32_BAD_CLUSTER || next < 2u || next - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }
        cluster = next;
        ++index;
    }
    file->cachedCluster = cluster;
    file->cachedClusterIndex = index;
    *clusterFound = cluster;
    return FAT32_OK;
}

enum Fat32Result fat32_write_at(struct Fat32Volume* const volume, struct Fat32File* const file, const uint32_t offset,
                                const uint8_t* const source, const uint32_t count, uint32_t* const bytesWritten)
{
    if (volume == 0 || file == 0 || bytesWritten == 0 || (source == 0 && count != 0u) || offset > file->size ||
        count > 0xffffffffu - offset)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    *bytesWritten = 0u;
    if (count == 0u)
    {
        return FAT32_OK;
    }

    const uint32_t clusterSize = (uint32_t)volume->sectorsPerCluster * FAT32_SECTOR_SIZE;
    uint32_t position = offset;
    while (*bytesWritten < count)
    {
        const uint32_t clusterIndex = position / clusterSize;
        uint32_t cluster = 0u;
        enum Fat32Result result = get_or_allocate_file_cluster(volume, file, clusterIndex, &cluster);
        if (result != FAT32_OK)
        {
            return result;
        }

        const uint32_t clusterOffset = position % clusterSize;
        const uint32_t sector = cluster_first_sector(volume, cluster) + clusterOffset / FAT32_SECTOR_SIZE;
        const uint32_t sectorOffset = clusterOffset % FAT32_SECTOR_SIZE;
        const uint32_t available = FAT32_SECTOR_SIZE - sectorOffset;
        const uint32_t remaining = count - *bytesWritten;
        const uint32_t copyCount = remaining < available ? remaining : available;
        if (!read_sector(volume, sector))
        {
            return FAT32_ERROR_STORAGE;
        }
        for (uint32_t i = 0u; i < copyCount; ++i)
        {
            volume->sector[sectorOffset + i] = source[*bytesWritten + i];
        }
        if (!write_sector(volume, sector))
        {
            return FAT32_ERROR_STORAGE;
        }
        position += copyCount;
        *bytesWritten += copyCount;
    }

    if (position > file->size)
    {
        file->size = position;
        return update_file_entry(volume, file);
    }
    return FAT32_OK;
}

enum Fat32Result fat32_read_file(struct Fat32Volume* const volume, struct Fat32File* const file,
                                 uint8_t* const destination, const uint32_t capacity)
{
    if (volume == 0 || file == 0 || destination == 0)
    {
        return FAT32_ERROR_UNSUPPORTED;
    }
    if (file->size > capacity)
    {
        return FAT32_ERROR_BUFFER_TOO_SMALL;
    }
    uint32_t bytesRead = 0u;
    const enum Fat32Result result = fat32_read_at(volume, file, 0u, destination, file->size, &bytesRead);
    return result == FAT32_OK && bytesRead != file->size ? FAT32_ERROR_CHAIN : result;
}
