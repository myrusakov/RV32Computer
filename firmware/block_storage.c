#include "block_storage.h"

#include <stdint.h>

#define STORAGE_SECTOR_LOW (*(volatile uint32_t*)0x10006000u)
#define STORAGE_SECTOR_HIGH (*(volatile uint32_t*)0x10006004u)
#define STORAGE_DESTINATION (*(volatile uint32_t*)0x10006008u)
#define STORAGE_COUNT (*(volatile uint32_t*)0x1000600cu)
#define STORAGE_COMMAND (*(volatile uint32_t*)0x10006010u)
#define STORAGE_STATUS (*(volatile const uint32_t*)0x10006014u)
#define STORAGE_SECTOR_SIZE (*(volatile const uint32_t*)0x10006018u)
#define STORAGE_SECTOR_COUNT_LOW (*(volatile const uint32_t*)0x1000601cu)
#define STORAGE_SECTOR_COUNT_HIGH (*(volatile const uint32_t*)0x10006020u)
#define STORAGE_ERROR (*(volatile const uint32_t*)0x10006024u)
#define STORAGE_INTERRUPT_ENABLE (*(volatile uint32_t*)0x10006028u)
#define STORAGE_INTERRUPT_STATUS (*(volatile uint32_t*)0x1000602cu)
#define STORAGE_PIO_DATA (*(volatile const uint32_t*)0x10006030u)
#define STORAGE_PIO_REMAINING (*(volatile const uint32_t*)0x10006034u)

#define STORAGE_COMMAND_READ 1u
#define STORAGE_COMMAND_READ_PIO 2u
#define STORAGE_COMMAND_WRITE 3u
#define STORAGE_STATUS_PRESENT 1u
#define STORAGE_STATUS_BUSY (1u << 1u)
#define STORAGE_STATUS_ERROR (1u << 2u)
#define STORAGE_STATUS_DATA_READY (1u << 3u)
#define STORAGE_INTERRUPT_COMPLETION 1u

int block_storage_is_present(void)
{
    return (STORAGE_STATUS & STORAGE_STATUS_PRESENT) != 0u && STORAGE_SECTOR_SIZE == BLOCK_STORAGE_SECTOR_SIZE &&
           STORAGE_SECTOR_COUNT_HIGH == 0u && STORAGE_SECTOR_COUNT_LOW != 0u;
}

uint32_t block_storage_sector_count(void)
{
    return STORAGE_SECTOR_COUNT_LOW;
}

uint32_t block_storage_last_error(void)
{
    return STORAGE_ERROR;
}

int block_storage_start_read(const uint32_t firstSector, const uint32_t sectorCount, void* const destination)
{
    if (!block_storage_is_present() || sectorCount == 0u || destination == 0)
    {
        return 0;
    }

    if ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
        return 0;
    }

    STORAGE_SECTOR_LOW = firstSector;
    STORAGE_SECTOR_HIGH = 0u;
    STORAGE_DESTINATION = (uint32_t)(uintptr_t)destination;
    STORAGE_COUNT = sectorCount;
    STORAGE_COMMAND = STORAGE_COMMAND_READ;

    return (STORAGE_STATUS & (STORAGE_STATUS_BUSY | STORAGE_STATUS_ERROR)) == STORAGE_STATUS_BUSY;
}

int block_storage_is_busy(void)
{
    return (STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u;
}

int block_storage_read_succeeded(void)
{
    return (STORAGE_STATUS & (STORAGE_STATUS_BUSY | STORAGE_STATUS_ERROR)) == 0u;
}

void block_storage_set_completion_interrupt_enabled(const int enabled)
{
    STORAGE_INTERRUPT_ENABLE = enabled ? STORAGE_INTERRUPT_COMPLETION : 0u;
}

int block_storage_completion_interrupt_pending(void)
{
    return (STORAGE_INTERRUPT_STATUS & STORAGE_INTERRUPT_COMPLETION) != 0u;
}

void block_storage_acknowledge_completion_interrupt(void)
{
    STORAGE_INTERRUPT_STATUS = STORAGE_INTERRUPT_COMPLETION;
}

int block_storage_pio_read(const uint32_t firstSector, const uint32_t sectorCount, void* const destination)
{
    uint8_t* output = (uint8_t*)destination;
    if (!block_storage_is_present() || sectorCount == 0u || destination == 0)
    {
        return 0;
    }
    if ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
        return 0;
    }

    STORAGE_SECTOR_LOW = firstSector;
    STORAGE_SECTOR_HIGH = 0u;
    STORAGE_COUNT = sectorCount;
    STORAGE_COMMAND = STORAGE_COMMAND_READ_PIO;

    while ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
        const uint32_t status = STORAGE_STATUS;
        if ((status & STORAGE_STATUS_ERROR) != 0u)
        {
            return 0;
        }
        if ((status & STORAGE_STATUS_DATA_READY) != 0u)
        {
            *output++ = (uint8_t)STORAGE_PIO_DATA;
        }
    }

    return block_storage_read_succeeded() && STORAGE_PIO_REMAINING == 0u;
}

int block_storage_read(const uint32_t firstSector, const uint32_t sectorCount, void* const destination)
{
#if defined(BLOCK_STORAGE_USE_PIO)
    return block_storage_pio_read(firstSector, sectorCount, destination);
#else
    if (!block_storage_start_read(firstSector, sectorCount, destination))
    {
        return 0;
    }

    while (block_storage_is_busy())
    {
    }

    return block_storage_read_succeeded();
#endif
}

int block_storage_start_write(const uint32_t firstSector, const uint32_t sectorCount, const void* const source)
{
    if (!block_storage_is_present() || sectorCount == 0u || source == 0)
    {
        return 0;
    }
    if ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
        return 0;
    }

    STORAGE_SECTOR_LOW = firstSector;
    STORAGE_SECTOR_HIGH = 0u;
    STORAGE_DESTINATION = (uint32_t)(uintptr_t)source;
    STORAGE_COUNT = sectorCount;
    STORAGE_COMMAND = STORAGE_COMMAND_WRITE;

    return (STORAGE_STATUS & (STORAGE_STATUS_BUSY | STORAGE_STATUS_ERROR)) == STORAGE_STATUS_BUSY;
}

int block_storage_write(const uint32_t firstSector, const uint32_t sectorCount, const void* const source)
{
    if (!block_storage_start_write(firstSector, sectorCount, source))
    {
        return 0;
    }

    while (block_storage_is_busy())
    {
    }

    return block_storage_read_succeeded();
}
