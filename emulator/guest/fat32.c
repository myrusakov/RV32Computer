#include "fat32.h"

#include "block_storage.h"

#define FAT32_MIN_CLUSTERS 65525u
#define FAT32_MAX_DATA_CLUSTER 0x0ffffff5u
#define FAT32_END_OF_CHAIN 0x0ffffff8u
#define FAT32_BAD_CLUSTER 0x0ffffff7u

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

    uint32_t cluster = volume->rootCluster;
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
                if (entry[0] == 0xe5u || attributes == 0x0fu || (attributes & 0x18u) != 0u)
                {
                    continue;
                }

                if (short_name_matches(entry, shortName))
                {
                    file->firstCluster = ((uint32_t)read_le16(&entry[20]) << 16u) | read_le16(&entry[26]);
                    file->size = read_le32(&entry[28]);
                    if (file->size != 0u &&
                        (file->firstCluster < 2u || file->firstCluster - 2u >= volume->clusterCount))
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
    if (file->size == 0u)
    {
        return FAT32_OK;
    }

    uint32_t cluster = file->firstCluster;
    uint32_t remaining = file->size;
    uint32_t destinationOffset = 0u;
    for (uint32_t visited = 0u; visited < volume->clusterCount && remaining != 0u; ++visited)
    {
        if (cluster < 2u || cluster - 2u >= volume->clusterCount)
        {
            return FAT32_ERROR_CHAIN;
        }

        const uint32_t firstSector = cluster_first_sector(volume, cluster);
        for (uint32_t sectorIndex = 0u; sectorIndex < volume->sectorsPerCluster && remaining != 0u; ++sectorIndex)
        {
            if (!read_sector(volume, firstSector + sectorIndex))
            {
                return FAT32_ERROR_STORAGE;
            }

            const uint32_t copyCount = remaining < FAT32_SECTOR_SIZE ? remaining : FAT32_SECTOR_SIZE;
            for (uint32_t i = 0u; i < copyCount; ++i)
            {
                destination[destinationOffset + i] = volume->sector[i];
            }
            destinationOffset += copyCount;
            remaining -= copyCount;
        }

        if (remaining == 0u)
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
    }

    return FAT32_ERROR_CHAIN;
}
