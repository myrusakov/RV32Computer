#include "block_storage.h"

#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)

static uint8_t sector[BLOCK_STORAGE_SECTOR_SIZE];

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static int matches_test_image(void)
{
    static const char expected[] = "RV32 block storage test sector";
    for (uint32_t i = 0; i < sizeof(expected) - 1u; ++i)
    {
        if (sector[i] != (uint8_t)expected[i])
        {
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    if (!block_storage_is_present())
    {
        uart_puts("Block storage unavailable\n");
        return 1;
    }

    if (!block_storage_read(0u, 1u, sector))
    {
        (void)block_storage_last_error();
        uart_puts("Block storage read failed\n");
        return 1;
    }
    if (!matches_test_image())
    {
        uart_puts("Block storage data mismatch\n");
        return 1;
    }

    uart_puts("Block storage read OK\n");
    return 0;
}
