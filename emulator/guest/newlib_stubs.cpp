#include <cstddef>
#include <cstdint>
#include <sys/stat.h>
#include <sys/types.h>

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

extern "C" ssize_t _write(const int file, const void* const buffer, const size_t count)
{
    if (file != 1 && file != 2)
    {
        return -1;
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
