#ifndef RV32_BLOCK_STORAGE_H
#define RV32_BLOCK_STORAGE_H

#include <stdint.h>

#define BLOCK_STORAGE_SECTOR_SIZE 512u

int block_storage_is_present(void);
uint32_t block_storage_sector_count(void);
uint32_t block_storage_last_error(void);
int block_storage_start_read(uint32_t firstSector, uint32_t sectorCount, void* destination);
int block_storage_is_busy(void);
int block_storage_read_succeeded(void);
void block_storage_set_completion_interrupt_enabled(int enabled);
int block_storage_completion_interrupt_pending(void);
void block_storage_acknowledge_completion_interrupt(void);
int block_storage_pio_read(uint32_t firstSector, uint32_t sectorCount, void* destination);
int block_storage_read(uint32_t firstSector, uint32_t sectorCount, void* destination);
int block_storage_start_write(uint32_t firstSector, uint32_t sectorCount, const void* source);
int block_storage_write(uint32_t firstSector, uint32_t sectorCount, const void* source);

#endif
