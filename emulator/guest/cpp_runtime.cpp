#include <stddef.h>
#include <stdint.h>

extern "C" void* malloc(size_t size);
extern "C" void free(void* pointer);

namespace
{
[[noreturn]] void allocation_failed()
{
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000u);
    const char* message = "C++ allocation failed\n";
    while (*message != '\0')
    {
        *uart = static_cast<uint8_t>(*message++);
    }
    __asm__ volatile("ebreak");
    for (;;)
    {
    }
}
} // namespace

void* operator new(const size_t size)
{
    if (void* const pointer = malloc(size))
    {
        return pointer;
    }
    allocation_failed();
}

void* operator new[](const size_t size)
{
    return operator new(size);
}

void operator delete(void* const pointer) noexcept
{
    free(pointer);
}

void operator delete[](void* const pointer) noexcept
{
    free(pointer);
}

void operator delete(void* const pointer, const size_t) noexcept
{
    free(pointer);
}

void operator delete[](void* const pointer, const size_t) noexcept
{
    free(pointer);
}

extern "C" [[noreturn]] void __cxa_pure_virtual()
{
    allocation_failed();
}
