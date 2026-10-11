#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)

#define STORAGE_SECTOR_LOW (*(volatile uint32_t*)0x10006000u)
#define STORAGE_SECTOR_HIGH (*(volatile uint32_t*)0x10006004u)
#define STORAGE_DESTINATION (*(volatile uint32_t*)0x10006008u)
#define STORAGE_COUNT (*(volatile uint32_t*)0x1000600cu)
#define STORAGE_COMMAND (*(volatile uint32_t*)0x10006010u)
#define STORAGE_STATUS (*(volatile const uint32_t*)0x10006014u)
#define STORAGE_SECTOR_SIZE (*(volatile const uint32_t*)0x10006018u)
#define STORAGE_SECTOR_COUNT_LOW (*(volatile const uint32_t*)0x1000601cu)
#define STORAGE_ERROR (*(volatile const uint32_t*)0x10006024u)

#define STORAGE_COMMAND_READ 1u
#define STORAGE_STATUS_PRESENT 1u
#define STORAGE_STATUS_BUSY (1u << 1u)
#define STORAGE_STATUS_ERROR (1u << 2u)
#define SECTOR_SIZE 512u

static uint8_t sector[SECTOR_SIZE];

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
    if ((STORAGE_STATUS & STORAGE_STATUS_PRESENT) == 0u || STORAGE_SECTOR_SIZE != SECTOR_SIZE ||
        STORAGE_SECTOR_COUNT_LOW == 0u)
    {
        uart_puts("Block storage unavailable\n");
        return 1;
    }

    STORAGE_SECTOR_LOW = 0u;
    STORAGE_SECTOR_HIGH = 0u;
    STORAGE_DESTINATION = (uint32_t)(uintptr_t)sector;
    STORAGE_COUNT = 1u;
    STORAGE_COMMAND = STORAGE_COMMAND_READ;

    while ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
    }

    if ((STORAGE_STATUS & STORAGE_STATUS_ERROR) != 0u)
    {
        (void)STORAGE_ERROR;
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
