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

#define STORAGE_COMMAND_READ 1u
#define STORAGE_STATUS_PRESENT 1u
#define STORAGE_STATUS_BUSY (1u << 1u)
#define STORAGE_STATUS_ERROR (1u << 2u)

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

int block_storage_read(const uint32_t firstSector, const uint32_t sectorCount, void* const destination)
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

    while ((STORAGE_STATUS & STORAGE_STATUS_BUSY) != 0u)
    {
    }

    return (STORAGE_STATUS & STORAGE_STATUS_ERROR) == 0u;
}
