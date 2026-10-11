#ifndef RV32_BLOCK_STORAGE_H
#define RV32_BLOCK_STORAGE_H

#include <stdint.h>

#define BLOCK_STORAGE_SECTOR_SIZE 512u

int block_storage_is_present(void);
uint32_t block_storage_sector_count(void);
uint32_t block_storage_last_error(void);
int block_storage_read(uint32_t firstSector, uint32_t sectorCount, void* destination);

#endif
