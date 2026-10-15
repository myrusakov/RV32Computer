#include <stddef.h>
#include <stdint.h>

extern "C" void* malloc(size_t size);
extern "C" void free(void* pointer);
extern "C" uint32_t rv32_heap_free_bytes(void);
extern "C" uint32_t rv32_heap_largest_free_block(void);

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
    volatile uint32_t* const uart = reinterpret_cast<volatile uint32_t*>(0x10000000u);
    if (value == 0U)
    {
        *uart = static_cast<uint8_t>('0');
        return;
    }

    constexpr uint32_t decimalPlaces[] = {1000000000U, 100000000U, 10000000U, 1000000U, 100000U,
                                          10000U,      1000U,      100U,      10U,      1U};
    bool outputStarted = false;
    for (const uint32_t place : decimalPlaces)
    {
        uint32_t digit = 0U;
        while (value >= place)
        {
            value -= place;
            ++digit;
        }
        if (digit != 0U || outputStarted)
        {
            *uart = static_cast<uint8_t>('0' + digit);
            outputStarted = true;
        }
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

[[noreturn]] void allocationFailed(const size_t size, const uintptr_t caller)
{
    runtimeWrite("C++ allocation failed: requested=");
    runtimeWriteUnsigned(static_cast<uint32_t>(size));
    runtimeWrite(" free=");
    runtimeWriteUnsigned(rv32_heap_free_bytes());
    runtimeWrite(" largest_free=");
    runtimeWriteUnsigned(rv32_heap_largest_free_block());
    runtimeWrite(" caller=");
    runtimeWriteUnsigned(static_cast<uint32_t>(caller));
    runtimeFailure("\n");
}
} // namespace

void* operator new(const size_t size)
{
    if (void* const pointer = malloc(size))
    {
        return pointer;
    }
    allocationFailed(size, reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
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
