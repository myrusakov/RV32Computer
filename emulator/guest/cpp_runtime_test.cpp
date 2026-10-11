#include <stddef.h>
#include <stdint.h>

#define UART_TXDATA (*reinterpret_cast<volatile uint32_t*>(0x10000000u))

extern "C" void* calloc(size_t count, size_t size);
extern "C" void free(void* pointer);
extern "C" void* realloc(void* pointer, size_t size);
extern "C" void* memcpy(void* destination, const void* source, size_t size);
extern "C" void* memmove(void* destination, const void* source, size_t size);
extern "C" void* memset(void* destination, int value, size_t size);

namespace
{
volatile uint32_t startupMarker;
uint32_t liveObjects;

void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TXDATA = static_cast<uint8_t>(*text++);
    }
}

class StartupProbe
{
  public:
    StartupProbe()
    {
        startupMarker = 0x43505031u;
    }
};

StartupProbe startupProbe;

class Number
{
  public:
    explicit Number(const uint32_t value = 0u) : _value(value)
    {
        ++liveObjects;
    }

    virtual ~Number()
    {
        --liveObjects;
    }

    virtual uint32_t transformed() const
    {
        return _value;
    }

  protected:
    uint32_t _value;
};

class SquaredNumber final : public Number
{
  public:
    explicit SquaredNumber(const uint32_t value) : Number(value) {}

    uint32_t transformed() const override
    {
        return _value * _value;
    }
};

class NumberList
{
  public:
    ~NumberList()
    {
        delete[] _values;
    }

    bool push_back(const uint32_t value)
    {
        if (_size == _capacity)
        {
            const size_t newCapacity = _capacity == 0u ? 4u : _capacity * 2u;
            uint32_t* const replacement = new uint32_t[newCapacity];
            for (size_t i = 0u; i < _size; ++i)
            {
                replacement[i] = _values[i];
            }
            delete[] _values;
            _values = replacement;
            _capacity = newCapacity;
        }
        _values[_size++] = value;
        return true;
    }

    uint32_t sum() const
    {
        uint32_t result = 0u;
        for (size_t i = 0u; i < _size; ++i)
        {
            result += _values[i];
        }
        return result;
    }

  private:
    uint32_t* _values = nullptr;
    size_t _size = 0u;
    size_t _capacity = 0u;
};
} // namespace

extern "C" int main()
{
    if (startupMarker != 0x43505031u)
    {
        uart_puts("C++ global constructor FAILED\n");
        return 1;
    }

    NumberList values;
    for (uint32_t value = 0u; value < 20u; ++value)
    {
        SquaredNumber* const number = new SquaredNumber(value);
        Number* const polymorphic = number;
        values.push_back(polymorphic->transformed());
        delete polymorphic;
    }

    if (values.sum() != 2470u || liveObjects != 0u)
    {
        uart_puts("C++ heap or virtual dispatch FAILED\n");
        return 1;
    }

    uint8_t* first = new uint8_t[64];
    for (uint32_t i = 0u; i < 64u; ++i)
    {
        first[i] = static_cast<uint8_t>(i ^ 0x5au);
    }
    const uintptr_t firstAddress = reinterpret_cast<uintptr_t>(first);
    delete[] first;

    uint8_t* const reused = new uint8_t[64];
    if (reinterpret_cast<uintptr_t>(reused) != firstAddress)
    {
        uart_puts("C++ heap reuse FAILED\n");
        return 1;
    }
    delete[] reused;

    uint32_t* resized = static_cast<uint32_t*>(calloc(4u, sizeof(uint32_t)));
    if (resized == nullptr || resized[0] != 0u || resized[3] != 0u)
    {
        uart_puts("C++ calloc FAILED\n");
        return 1;
    }
    resized[0] = 0x12345678u;
    resized[3] = 0x87654321u;
    resized = static_cast<uint32_t*>(realloc(resized, 8u * sizeof(uint32_t)));
    if (resized == nullptr || resized[0] != 0x12345678u || resized[3] != 0x87654321u)
    {
        uart_puts("C++ realloc FAILED\n");
        return 1;
    }
    free(resized);

    uint8_t source[16];
    uint8_t destination[16];
    memset(source, 0x5a, sizeof(source));
    memcpy(destination, source, sizeof(source));
    memmove(destination + 2, destination, 8u);
    if (destination[0] != 0x5au || destination[2] != 0x5au || destination[9] != 0x5au)
    {
        uart_puts("C++ memory functions FAILED\n");
        return 1;
    }

    uart_puts("RV32I C++ runtime OK\n");
    return 0;
}
