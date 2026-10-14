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
void runtimeWrite(const char* message)
{
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000u);
    while (*message != '\0')
    {
        *uart = static_cast<uint8_t>(*message++);
    }
}

void runtimeWriteUnsigned(uint32_t value)
{
    char digits[10];
    size_t count = 0U;
    do
    {
        digits[count++] = static_cast<char>('0' + value % 10U);
        value /= 10U;
    } while (value != 0U);

    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000u);
    while (count != 0U)
    {
        *uart = static_cast<uint8_t>(digits[--count]);
    }
}

[[noreturn]] void runtimeFailure(const char* message)
{
    runtimeWrite(message);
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

extern "C" [[noreturn]] void __assert_func(const char* file, const int line, const char* function,
                                           const char* expression)
{
    runtimeWrite("C++ assertion failed: ");
    runtimeWrite(expression);
    runtimeWrite(" at ");
    runtimeWrite(file);
    runtimeWrite(":");
    runtimeWriteUnsigned(static_cast<uint32_t>(line));
    runtimeWrite(" in ");
    runtimeWrite(function);
    runtimeFailure("\n");
}
