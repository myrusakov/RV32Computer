#ifndef RV32_FILESYSTEM_H
#define RV32_FILESYSTEM_H

#include "fat32.h"

#include <stdint.h>

struct Rv32Directory
{
    struct Fat32DirectoryIterator iterator;
    uint8_t open;
};

struct Rv32DirectoryEntry
{
    char name[FAT32_MAX_FILENAME_LENGTH + 1u];
    char shortName[13];
    uint32_t size;
    uint8_t isDirectory;
};

#ifdef __cplusplus
extern "C"
{
#endif

    int rv32_filesystem_mount(void);
    int rv32_filesystem_open(const char* path);
    int rv32_filesystem_open_mode(const char* path, int readable, int writable, int create, int truncate, int append);
    int rv32_filesystem_close(int fileDescriptor);
    int32_t rv32_filesystem_read(int fileDescriptor, void* destination, uint32_t count);
    int32_t rv32_filesystem_write(int fileDescriptor, const void* source, uint32_t count);
    int32_t rv32_filesystem_seek(int fileDescriptor, int32_t offset, int origin);
    int rv32_filesystem_size(int fileDescriptor, uint32_t* size);
    int rv32_filesystem_replace(const char* sourcePath, const char* destinationPath);
    int rv32_filesystem_open_directory(const char* path, struct Rv32Directory* directory);
    int rv32_filesystem_read_directory(struct Rv32Directory* directory, struct Rv32DirectoryEntry* entry);
    int rv32_filesystem_is_file(const char* path);
    int rv32_filesystem_is_directory(const char* path);

#ifdef __cplusplus
}
#endif

#endif
