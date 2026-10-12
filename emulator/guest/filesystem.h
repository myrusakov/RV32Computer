#ifndef RV32_FILESYSTEM_H
#define RV32_FILESYSTEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    int rv32_filesystem_mount(void);
    int rv32_filesystem_open(const char* path);
    int rv32_filesystem_close(int fileDescriptor);
    int32_t rv32_filesystem_read(int fileDescriptor, void* destination, uint32_t count);
    int32_t rv32_filesystem_seek(int fileDescriptor, int32_t offset, int origin);
    int rv32_filesystem_size(int fileDescriptor, uint32_t* size);

#ifdef __cplusplus
}
#endif

#endif
