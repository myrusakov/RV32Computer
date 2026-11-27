#include "filesystem.h"

#include "fat32.h"

#include <stdint.h>

#define RV32_FILESYSTEM_FIRST_DESCRIPTOR 3
#define RV32_FILESYSTEM_DESCRIPTOR_COUNT 8
#define RV32_SEEK_SET 0
#define RV32_SEEK_CUR 1
#define RV32_SEEK_END 2

struct OpenFile
{
    struct Fat32File file;
    uint32_t position;
    uint8_t inUse;
    uint8_t readable;
    uint8_t writable;
};

static struct Fat32Volume volume;
static struct OpenFile openFiles[RV32_FILESYSTEM_DESCRIPTOR_COUNT];
static uint8_t mounted;

static struct OpenFile* get_open_file(const int fileDescriptor)
{
    const int index = fileDescriptor - RV32_FILESYSTEM_FIRST_DESCRIPTOR;
    if (index < 0 || index >= RV32_FILESYSTEM_DESCRIPTOR_COUNT || openFiles[index].inUse == 0u)
    {
        return 0;
    }
    return &openFiles[index];
}

int rv32_filesystem_mount(void)
{
    mounted = 0u;
    for (uint32_t i = 0u; i < RV32_FILESYSTEM_DESCRIPTOR_COUNT; ++i)
    {
        openFiles[i].inUse = 0u;
    }

    if (fat32_mount(&volume) != FAT32_OK)
    {
        return -1;
    }
    mounted = 1u;
    return 0;
}

int rv32_filesystem_open(const char* const path)
{
    return rv32_filesystem_open_mode(path, 1, 0, 0, 0, 0);
}

int rv32_filesystem_open_mode(const char* const path, const int readable, const int writable, const int create,
                              const int truncate, const int append)
{
    if (mounted == 0u && rv32_filesystem_mount() != 0)
    {
        return -1;
    }

    uint32_t index = 0u;
    while (index < RV32_FILESYSTEM_DESCRIPTOR_COUNT && openFiles[index].inUse != 0u)
    {
        ++index;
    }
    if (index == RV32_FILESYSTEM_DESCRIPTOR_COUNT)
    {
        return -1;
    }

    const enum Fat32Result result = writable || create || truncate
                                        ? fat32_open_path_mode(&volume, path, create, truncate, &openFiles[index].file)
                                        : fat32_open_path(&volume, path, &openFiles[index].file);
    if (result != FAT32_OK)
    {
        return -1;
    }

    openFiles[index].position = append ? openFiles[index].file.size : 0u;
    openFiles[index].inUse = 1u;
    openFiles[index].readable = readable != 0;
    openFiles[index].writable = writable != 0;
    return (int)index + RV32_FILESYSTEM_FIRST_DESCRIPTOR;
}

int rv32_filesystem_close(const int fileDescriptor)
{
    struct OpenFile* const openFile = get_open_file(fileDescriptor);
    if (openFile == 0)
    {
        return -1;
    }
    openFile->inUse = 0u;
    return 0;
}

int32_t rv32_filesystem_read(const int fileDescriptor, void* const destination, const uint32_t count)
{
    struct OpenFile* const openFile = get_open_file(fileDescriptor);
    if (openFile == 0 || openFile->readable == 0u || (destination == 0 && count != 0u) || count > INT32_MAX)
    {
        return -1;
    }

    uint32_t bytesRead = 0u;
    const enum Fat32Result result =
        fat32_read_at(&volume, &openFile->file, openFile->position, (uint8_t*)destination, count, &bytesRead);
    if (result != FAT32_OK)
    {
        return -1;
    }
    openFile->position += bytesRead;
    return (int32_t)bytesRead;
}

int32_t rv32_filesystem_write(const int fileDescriptor, const void* const source, const uint32_t count)
{
    struct OpenFile* const openFile = get_open_file(fileDescriptor);
    if (openFile == 0 || openFile->writable == 0u || (source == 0 && count != 0u) || count > INT32_MAX)
    {
        return -1;
    }

    uint32_t bytesWritten = 0u;
    const enum Fat32Result result =
        fat32_write_at(&volume, &openFile->file, openFile->position, (const uint8_t*)source, count, &bytesWritten);
    if (result != FAT32_OK)
    {
        return -1;
    }
    openFile->position += bytesWritten;
    return (int32_t)bytesWritten;
}

int32_t rv32_filesystem_seek(const int fileDescriptor, const int32_t offset, const int origin)
{
    struct OpenFile* const openFile = get_open_file(fileDescriptor);
    if (openFile == 0)
    {
        return -1;
    }

    int64_t base;
    if (origin == RV32_SEEK_SET)
    {
        base = 0;
    }
    else if (origin == RV32_SEEK_CUR)
    {
        base = openFile->position;
    }
    else if (origin == RV32_SEEK_END)
    {
        base = openFile->file.size;
    }
    else
    {
        return -1;
    }

    const int64_t position = base + offset;
    if (position < 0 || position > INT32_MAX)
    {
        return -1;
    }
    openFile->position = (uint32_t)position;
    return (int32_t)position;
}

int rv32_filesystem_size(const int fileDescriptor, uint32_t* const size)
{
    struct OpenFile* const openFile = get_open_file(fileDescriptor);
    if (openFile == 0 || size == 0)
    {
        return -1;
    }
    *size = openFile->file.size;
    return 0;
}

int rv32_filesystem_replace(const char* const sourcePath, const char* const destinationPath)
{
    if (mounted == 0u && rv32_filesystem_mount() != 0)
    {
        return -1;
    }

    return fat32_replace_path(&volume, sourcePath, destinationPath) == FAT32_OK ? 0 : -1;
}

int rv32_filesystem_open_directory(const char* const path, struct Rv32Directory* const directory)
{
    if (directory == 0 || (mounted == 0u && rv32_filesystem_mount() != 0))
    {
        return -1;
    }
    if (fat32_open_directory(&volume, path, &directory->iterator) != FAT32_OK)
    {
        directory->open = 0u;
        return -1;
    }
    directory->open = 1u;
    return 0;
}

int rv32_filesystem_read_directory(struct Rv32Directory* const directory, struct Rv32DirectoryEntry* const entry)
{
    if (directory == 0 || entry == 0 || directory->open == 0u)
    {
        return -1;
    }

    struct Fat32DirectoryEntry fatEntry;
    const enum Fat32Result result = fat32_read_directory(&volume, &directory->iterator, &fatEntry);
    if (result == FAT32_ERROR_NOT_FOUND)
    {
        return 0;
    }
    if (result != FAT32_OK)
    {
        return -1;
    }

    uint32_t i = 0u;
    do
    {
        entry->name[i] = fatEntry.name[i];
    } while (fatEntry.name[i++] != '\0');
    i = 0u;
    do
    {
        entry->shortName[i] = fatEntry.shortName[i];
    } while (fatEntry.shortName[i++] != '\0');
    entry->size = fatEntry.size;
    entry->isDirectory = (fatEntry.attributes & FAT32_ATTRIBUTE_DIRECTORY) != 0u;
    return 1;
}

int rv32_filesystem_is_file(const char* const path)
{
    if (path == 0 || (mounted == 0u && rv32_filesystem_mount() != 0))
    {
        return 0;
    }

    struct Fat32File file;
    return fat32_open_path(&volume, path, &file) == FAT32_OK;
}

int rv32_filesystem_is_directory(const char* const path)
{
    if (path == 0)
    {
        return 0;
    }
    struct Rv32Directory directory;
    return rv32_filesystem_open_directory(path, &directory) == 0;
}
