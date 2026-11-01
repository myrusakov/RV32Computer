#ifndef RV32_FAT32_H
#define RV32_FAT32_H

#include <stdint.h>

#define FAT32_SECTOR_SIZE 512u
#define FAT32_MAX_FILENAME_LENGTH 255u
#define FAT32_ATTRIBUTE_DIRECTORY 0x10u

enum Fat32Result
{
    FAT32_OK = 0,
    FAT32_ERROR_STORAGE,
    FAT32_ERROR_BOOT_SECTOR,
    FAT32_ERROR_UNSUPPORTED,
    FAT32_ERROR_NOT_FOUND,
    FAT32_ERROR_CHAIN,
    FAT32_ERROR_BUFFER_TOO_SMALL,
    FAT32_ERROR_NO_SPACE
};

struct Fat32Volume
{
    uint32_t totalSectors;
    uint32_t fatFirstSector;
    uint32_t fatSectors;
    uint32_t dataFirstSector;
    uint32_t clusterCount;
    uint32_t rootCluster;
    uint32_t nextFreeCluster;
    uint32_t cachedFatSector;
    uint8_t sectorsPerCluster;
    uint8_t fatCount;
    uint8_t fatSectorValid;
    uint8_t sector[FAT32_SECTOR_SIZE];
    uint8_t fatSector[FAT32_SECTOR_SIZE];
};

struct Fat32File
{
    uint32_t firstCluster;
    uint32_t size;
    uint32_t cachedCluster;
    uint32_t cachedClusterIndex;
    uint32_t directorySector;
    uint16_t directoryOffset;
};

struct Fat32DirectoryIterator
{
    uint32_t cluster;
    uint32_t visitedClusters;
    uint32_t sectorIndex;
    uint32_t entryOffset;
    uint8_t finished;
};

struct Fat32DirectoryEntry
{
    char name[FAT32_MAX_FILENAME_LENGTH + 1u];
    char shortName[13];
    uint32_t firstCluster;
    uint32_t size;
    uint8_t attributes;
};

enum Fat32Result fat32_mount(struct Fat32Volume* volume);
enum Fat32Result fat32_open_root(struct Fat32Volume* volume, const char shortName[11], struct Fat32File* file);
enum Fat32Result fat32_open_path(struct Fat32Volume* volume, const char* path, struct Fat32File* file);
enum Fat32Result fat32_open_path_mode(struct Fat32Volume* volume, const char* path, int create, int truncate,
                                      struct Fat32File* file);
enum Fat32Result fat32_replace_path(struct Fat32Volume* volume, const char* sourcePath, const char* destinationPath);
enum Fat32Result fat32_open_directory(struct Fat32Volume* volume, const char* path,
                                      struct Fat32DirectoryIterator* iterator);
enum Fat32Result fat32_read_directory(struct Fat32Volume* volume, struct Fat32DirectoryIterator* iterator,
                                      struct Fat32DirectoryEntry* entry);
enum Fat32Result fat32_read_at(struct Fat32Volume* volume, struct Fat32File* file, uint32_t offset,
                               uint8_t* destination, uint32_t count, uint32_t* bytesRead);
enum Fat32Result fat32_read_file(struct Fat32Volume* volume, struct Fat32File* file, uint8_t* destination,
                                 uint32_t capacity);
enum Fat32Result fat32_write_at(struct Fat32Volume* volume, struct Fat32File* file, uint32_t offset,
                                const uint8_t* source, uint32_t count, uint32_t* bytesWritten);

#endif
