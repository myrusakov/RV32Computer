#include "fat32.h"

#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)
#define TEST_FILE_SIZE 1300u

static const char testFileName[11] = {'H', 'E', 'R', 'O', 'E', 'S', ' ', ' ', 'T', 'X', 'T'};
static const char testPattern[] = "RV32 FAT32 multi-cluster file\n";

static struct Fat32Volume volume;
static uint8_t fileData[TEST_FILE_SIZE];

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static int file_contents_match(void)
{
    uint32_t patternIndex = 0u;
    for (uint32_t i = 0u; i < TEST_FILE_SIZE; ++i)
    {
        if (fileData[i] != (uint8_t)testPattern[patternIndex])
        {
            return 0;
        }

        ++patternIndex;
        if (testPattern[patternIndex] == '\0')
        {
            patternIndex = 0u;
        }
    }
    return 1;
}

int main(void)
{
    enum Fat32Result result = fat32_mount(&volume);
    if (result != FAT32_OK)
    {
        uart_puts("FAT32 mount failed\n");
        return 1;
    }

    struct Fat32File file;
    result = fat32_open_root(&volume, testFileName, &file);
    if (result != FAT32_OK || file.size != TEST_FILE_SIZE)
    {
        uart_puts("FAT32 file lookup failed\n");
        return 1;
    }

    result = fat32_read_file(&volume, &file, fileData, sizeof(fileData));
    if (result != FAT32_OK || !file_contents_match())
    {
        uart_puts("FAT32 file contents mismatch\n");
        return 1;
    }

    uart_puts("FAT32 file read OK\n");
    return 0;
}
