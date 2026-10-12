#include <stddef.h>
#include <stdint.h>

extern "C" void* malloc(size_t size);
extern "C" void free(void* pointer);

// Normally supplied by the C++ startup objects. Bare-metal guests deliberately
// link without those objects, but libstdc++ still uses this identity when it
// registers destructors for its global objects.
extern "C"
{
    void* __dso_handle = &__dso_handle;
}

namespace
{
[[noreturn]] void runtimeFailure(const char* message)
{
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000u);
    while (*message != '\0')
    {
        *uart = static_cast<uint8_t>(*message++);
    }
    __asm__ volatile("ebreak");
    for (;;)
    {
    }
}

[[noreturn]] void allocationFailed()
{
    runtimeFailure("C++ allocation failed\n");
}
} // namespace

void* operator new(const size_t size)
{
    if (void* const pointer = malloc(size))
    {
        return pointer;
    }
    allocationFailed();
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
    runtimeFailure("C++ pure virtual call\n");
}

extern "C" [[noreturn]] void abort()
{
    runtimeFailure("C++ abort\n");
}

extern "C" [[noreturn]] void __assert_func(const char*, int, const char*, const char*)
{
    runtimeFailure("C++ assertion failed\n");
}
