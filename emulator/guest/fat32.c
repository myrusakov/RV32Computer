#include "fat32.h"

#include "block_storage.h"

#define FAT32_MIN_CLUSTERS 65525u
#define FAT32_MAX_DATA_CLUSTER 0x0ffffff5u
#define FAT32_END_OF_CHAIN 0x0ffffff8u
#define FAT32_BAD_CLUSTER 0x0ffffff7u
#define FAT32_ATTRIBUTE_VOLUME_ID 0x08u
#define FAT32_ATTRIBUTE_DIRECTORY 0x10u
#define FAT32_ATTRIBUTE_LONG_NAME 0x0fu

struct Fat32DirectoryEntry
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

static int is_short_name_character(const char character)
{
    return (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || character == '_' ||
           character == '-' || character == '$' || character == '~';
}

static enum Fat32Result parse_path_component(const char** const path, char shortName[11], int* const isLast)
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

    for (uint32_t i = 0u; i < 11u; ++i)
    {
        shortName[i] = ' ';
    }

    uint32_t baseLength = 0u;
    uint32_t extensionLength = 0u;
    int inExtension = 0;
    while (*cursor != '\0' && !is_path_separator(*cursor))
    {
        const char character = uppercase_ascii(*cursor);
        if (character == '.')
        {
            if (inExtension || baseLength == 0u)
            {
                return FAT32_ERROR_UNSUPPORTED;
            }
            inExtension = 1;
        }
        else
        {
            if (!is_short_name_character(character))
            {
                return FAT32_ERROR_UNSUPPORTED;
            }
            if (!inExtension)
            {
                if (baseLength == 8u)
                {
                    return FAT32_ERROR_UNSUPPORTED;
                }
                shortName[baseLength++] = character;
            }
            else
            {
                if (extensionLength == 3u)
                {
                    return FAT32_ERROR_UNSUPPORTED;
                }
                shortName[8u + extensionLength++] = character;
            }
        }
        ++cursor;
    }

    if (baseLength == 0u || (inExtension && extensionLength == 0u))
    {
        return FAT32_ERROR_UNSUPPORTED;
    }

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

    if (!read_sector(volume, fatSector))
    {
        return FAT32_ERROR_STORAGE;
    }

    *next = read_le32(&volume->sector[entryOffset]) & 0x0fffffffu;
    return FAT32_OK;
}

static enum Fat32Result find_directory_entry(struct Fat32Volume* const volume, const uint32_t directoryCluster,
                                             const char shortName[11], struct Fat32DirectoryEntry* const found)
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

enum Fat32Result fat32_mount(struct Fat32Volume* const volume)
{
    if (volume == 0 || !block_storage_is_present())
    {
        return FAT32_ERROR_STORAGE;
    }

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

    struct Fat32DirectoryEntry entry;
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
        char shortName[11];
        int isLast = 0;
        enum Fat32Result result = parse_path_component(&path, shortName, &isLast);
        if (result != FAT32_OK)
        {
            return result;
        }

        struct Fat32DirectoryEntry entry;
        result = find_directory_entry(volume, directoryCluster, shortName, &entry);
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
            return FAT32_OK;
        }

        if ((entry.attributes & FAT32_ATTRIBUTE_DIRECTORY) == 0u)
        {
            return FAT32_ERROR_NOT_FOUND;
        }
        directoryCluster = entry.firstCluster;
    }
}

enum Fat32Result fat32_read_at(struct Fat32Volume* const volume, const struct Fat32File* const file,
                               const uint32_t offset, uint8_t* const destination, const uint32_t count,
                               uint32_t* const bytesRead)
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
    uint32_t clustersToSkip = offset >> clusterShift;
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
        --clustersToSkip;
    }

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
        clusterOffset = 0u;
    }

    return FAT32_OK;
}

enum Fat32Result fat32_read_file(struct Fat32Volume* const volume, const struct Fat32File* const file,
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
