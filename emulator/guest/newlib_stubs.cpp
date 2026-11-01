#include <cstddef>
#include <cstdint>
#if defined(RV32_ENABLE_FILESYSTEM)
#include <cerrno>
#include <fcntl.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>

#if defined(RV32_ENABLE_FILESYSTEM)
#include "filesystem.h"

extern "C" int _open(const char* const path, const int flags, ...)
{
    const int accessMode = flags & O_ACCMODE;
    const int readable = accessMode == O_RDONLY || accessMode == O_RDWR;
    const int writable = accessMode == O_WRONLY || accessMode == O_RDWR;
    const int fileDescriptor = rv32_filesystem_open_mode(path, readable, writable, (flags & O_CREAT) != 0,
                                                         (flags & O_TRUNC) != 0, (flags & O_APPEND) != 0);
    if (fileDescriptor < 0)
    {
        errno = ENOENT;
    }
    return fileDescriptor;
}

extern "C" int _close(const int file)
{
    if (rv32_filesystem_close(file) != 0)
    {
        errno = EBADF;
        return -1;
    }
    return 0;
}

extern "C" int _fstat(const int file, struct stat* const status)
{
    if (status == nullptr)
    {
        errno = EINVAL;
        return -1;
    }
    *status = {};

    if (file == 1 || file == 2)
    {
        status->st_mode = S_IFCHR;
        status->st_size = 0;
        return 0;
    }

    uint32_t size = 0U;
    if (rv32_filesystem_size(file, &size) != 0)
    {
        errno = EBADF;
        return -1;
    }
    status->st_mode = S_IFREG;
    status->st_size = static_cast<off_t>(size);
    return 0;
}

extern "C" int _isatty(const int file)
{
    return file == 1 || file == 2;
}

extern "C" off_t _lseek(const int file, const off_t offset, const int origin)
{
    const int32_t position = rv32_filesystem_seek(file, static_cast<int32_t>(offset), origin);
    if (position < 0)
    {
        errno = EINVAL;
        return static_cast<off_t>(-1);
    }
    return static_cast<off_t>(position);
}

extern "C" ssize_t _read(const int file, void* const buffer, const size_t count)
{
    const int32_t bytesRead = rv32_filesystem_read(file, buffer, static_cast<uint32_t>(count));
    if (bytesRead < 0)
    {
        errno = EIO;
        return -1;
    }
    return static_cast<ssize_t>(bytesRead);
}

#else
extern "C" int _close(int)
{
    return -1;
}

extern "C" int _fstat(int, struct stat* const status)
{
    if (status == nullptr)
    {
        return -1;
    }
    status->st_mode = S_IFCHR;
    return 0;
}

extern "C" int _isatty(int)
{
    return 1;
}

extern "C" off_t _lseek(int, off_t, int)
{
    return static_cast<off_t>(-1);
}

extern "C" ssize_t _read(int, void*, size_t)
{
    return -1;
}

#endif

extern "C" ssize_t _write(const int file, const void* const buffer, const size_t count)
{
    if (file != 1 && file != 2)
    {
#if defined(RV32_ENABLE_FILESYSTEM)
        const int32_t bytesWritten = rv32_filesystem_write(file, buffer, static_cast<uint32_t>(count));
        if (bytesWritten < 0)
        {
            errno = EIO;
            return -1;
        }
        return static_cast<ssize_t>(bytesWritten);
#else
        return -1;
#endif
    }

    const uint8_t* const bytes = static_cast<const uint8_t*>(buffer);
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000U);
    for (size_t i = 0U; i < count; ++i)
    {
        *uart = bytes[i];
    }
    return static_cast<ssize_t>(count);
}

extern "C" void* _sbrk(ptrdiff_t)
{
    return reinterpret_cast<void*>(-1);
}

extern "C" int _getpid()
{
    return 1;
}

extern "C" int _kill(int, int)
{
    return -1;
}

extern "C" int _getentropy(void*, size_t)
{
    return -1;
}

extern "C" [[noreturn]] void _exit(int)
{
    __asm__ volatile("ebreak");
    for (;;)
    {
    }
}
