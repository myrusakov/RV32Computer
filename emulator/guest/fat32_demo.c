#include "fat32.h"

#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)
#define TEST_FILE_SIZE 1300u
#define RANGE_OFFSET 400u
#define RANGE_SIZE 700u

static const char testFileName[11] = {'H', 'E', 'R', 'O', 'E', 'S', ' ', ' ', 'T', 'X', 'T'};
static const char testPattern[] = "RV32 FAT32 multi-cluster file\n";

static struct Fat32Volume volume;
static uint8_t fileData[TEST_FILE_SIZE];
static uint8_t rangeData[RANGE_SIZE];

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static int contents_match(const uint8_t* const data, const uint32_t size, const uint32_t fileOffset)
{
    uint32_t patternIndex = fileOffset;
    while (patternIndex >= sizeof(testPattern) - 1u)
    {
        patternIndex -= sizeof(testPattern) - 1u;
    }
    for (uint32_t i = 0u; i < size; ++i)
    {
        if (data[i] != (uint8_t)testPattern[patternIndex])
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

static int strings_equal(const char* left, const char* right)
{
    while (*left != '\0' && *right != '\0')
    {
        if (*left != *right)
        {
            return 0;
        }
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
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
    if (result != FAT32_OK || !contents_match(fileData, TEST_FILE_SIZE, 0u))
    {
        uart_puts("FAT32 file contents mismatch\n");
        return 1;
    }

    uint32_t bytesRead = 0u;
    result = fat32_read_at(&volume, &file, RANGE_OFFSET, rangeData, sizeof(rangeData), &bytesRead);
    if (result != FAT32_OK || bytesRead != sizeof(rangeData) ||
        !contents_match(rangeData, sizeof(rangeData), RANGE_OFFSET))
    {
        uart_puts("FAT32 range read failed\n");
        return 1;
    }

    result = fat32_open_path(&volume, "/data/test.agg", &file);
    if (result != FAT32_OK || file.size <= 29u)
    {
        uart_puts("FAT32 path lookup failed\n");
        return 1;
    }

    uint8_t aggHeader[2];
    result = fat32_read_at(&volume, &file, 0u, aggHeader, sizeof(aggHeader), &bytesRead);
    if (result != FAT32_OK || bytesRead != sizeof(aggHeader) || (aggHeader[0] == 0u && aggHeader[1] == 0u))
    {
        uart_puts("FAT32 nested file read failed\n");
        return 1;
    }

    result = fat32_open_path(&volume, "/DATA/Heroes II Data.agg", &file);
    if (result != FAT32_OK)
    {
        uart_puts("FAT32 long-name lookup failed\n");
        return 1;
    }
    result = fat32_open_path(&volume, "/DATA/HEROES~1.AGG", &file);
    if (result != FAT32_OK)
    {
        uart_puts("FAT32 short-alias lookup failed\n");
        return 1;
    }

    struct Fat32DirectoryIterator iterator;
    result = fat32_open_directory(&volume, "/data", &iterator);
    if (result != FAT32_OK)
    {
        uart_puts("FAT32 directory open failed\n");
        return 1;
    }

    uint32_t fileCount = 0u;
    int foundShortName = 0;
    int foundLongName = 0;
    int foundHeroes2 = 0;
    struct Fat32DirectoryEntry entry;
    while ((result = fat32_read_directory(&volume, &iterator, &entry)) == FAT32_OK)
    {
        ++fileCount;
        foundShortName |= strings_equal(entry.name, "TEST.AGG");
        foundLongName |= strings_equal(entry.name, "Heroes II Data.agg");
        foundHeroes2 |= strings_equal(entry.name, "HEROES2.AGG");
    }
    if (result != FAT32_ERROR_NOT_FOUND || fileCount != 3u || !foundShortName || !foundLongName || !foundHeroes2)
    {
        uart_puts("FAT32 directory enumeration failed\n");
        return 1;
    }

    uart_puts("FAT32 directory, LFN, path and range read OK\n");
    return 0;
}
