#ifndef RV32_FAT32_H
#define RV32_FAT32_H

#include <stdint.h>

#define FAT32_SECTOR_SIZE 512u

enum Fat32Result
{
    FAT32_OK = 0,
    FAT32_ERROR_STORAGE,
    FAT32_ERROR_BOOT_SECTOR,
    FAT32_ERROR_UNSUPPORTED,
    FAT32_ERROR_NOT_FOUND,
    FAT32_ERROR_CHAIN,
    FAT32_ERROR_BUFFER_TOO_SMALL
};

struct Fat32Volume
{
    uint32_t totalSectors;
    uint32_t fatFirstSector;
    uint32_t fatSectors;
    uint32_t dataFirstSector;
    uint32_t clusterCount;
    uint32_t rootCluster;
    uint8_t sectorsPerCluster;
    uint8_t sector[FAT32_SECTOR_SIZE];
};

struct Fat32File
{
    uint32_t firstCluster;
    uint32_t size;
};

enum Fat32Result fat32_mount(struct Fat32Volume* volume);
enum Fat32Result fat32_open_root(struct Fat32Volume* volume, const char shortName[11], struct Fat32File* file);
enum Fat32Result fat32_open_path(struct Fat32Volume* volume, const char* path, struct Fat32File* file);
enum Fat32Result fat32_read_at(struct Fat32Volume* volume, const struct Fat32File* file, uint32_t offset,
                               uint8_t* destination, uint32_t count, uint32_t* bytesRead);
enum Fat32Result fat32_read_file(struct Fat32Volume* volume, const struct Fat32File* file, uint8_t* destination,
                                 uint32_t capacity);

#endif
