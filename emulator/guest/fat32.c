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

static int read_sector(struct Fat32Volume* const volume, const uint32_t sector)
{
    return sector < volume->totalSectors && block_storage_read(sector, 1u, volume->sector);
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
    volume->sectorsPerCluster = sectorsPerCluster;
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
