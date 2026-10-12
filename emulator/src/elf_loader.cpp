#include "riscv32/elf_loader.h"

#include "riscv32/machine.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace
{
bool read16(const std::vector<uint8_t>& image, const std::size_t offset, uint16_t& value)
{
    if (offset > image.size() || image.size() - offset < 2U)
    {
        return false;
    }
    value = static_cast<uint16_t>(image[offset] | (static_cast<uint16_t>(image[offset + 1U]) << 8U));
    return true;
}

bool read32(const std::vector<uint8_t>& image, const std::size_t offset, uint32_t& value)
{
    if (offset > image.size() || image.size() - offset < 4U)
    {
        return false;
    }
    value = static_cast<uint32_t>(image[offset]) | (static_cast<uint32_t>(image[offset + 1U]) << 8U) |
            (static_cast<uint32_t>(image[offset + 2U]) << 16U) | (static_cast<uint32_t>(image[offset + 3U]) << 24U);
    return true;
}

riscv32::ElfLoadResult errorResult(const std::string& message)
{
    riscv32::ElfLoadResult result;
    result.error = message;
    return result;
}

bool rangeIsInside(const std::vector<uint8_t>& image, const uint32_t offset, const uint32_t size)
{
    return static_cast<uint64_t>(offset) + size <= static_cast<uint64_t>(image.size());
}

bool readString(const std::vector<uint8_t>& image, const uint32_t tableOffset, const uint32_t tableSize,
                const uint32_t nameOffset, std::string& value)
{
    if (nameOffset >= tableSize || !rangeIsInside(image, tableOffset, tableSize))
    {
        return false;
    }

    const std::size_t begin = static_cast<std::size_t>(tableOffset) + nameOffset;
    const std::size_t end = static_cast<std::size_t>(tableOffset) + tableSize;
    const auto terminator = std::find(image.begin() + begin, image.begin() + end, 0U);
    if (terminator == image.begin() + end)
    {
        return false;
    }
    value.assign(image.begin() + begin, terminator);
    return true;
}

bool readFunctionSymbols(const std::vector<uint8_t>& image, const uint32_t sectionHeaderOffset,
                         const uint16_t sectionHeaderEntrySize, const uint16_t sectionHeaderCount,
                         std::vector<riscv32::ElfFunctionSymbol>& symbols, std::string& error)
{
    constexpr std::size_t sectionHeaderSize = 40U;
    constexpr std::size_t symbolEntrySize = 16U;
    constexpr uint32_t symbolTableSection = 2U;
    constexpr uint32_t dynamicSymbolTableSection = 11U;
    constexpr uint8_t functionSymbol = 2U;

    if (sectionHeaderCount == 0U)
    {
        return true;
    }
    if (sectionHeaderOffset == 0U || sectionHeaderEntrySize < sectionHeaderSize ||
        static_cast<uint64_t>(sectionHeaderOffset) +
                static_cast<uint64_t>(sectionHeaderEntrySize) * sectionHeaderCount >
            static_cast<uint64_t>(image.size()))
    {
        error = "Invalid ELF section header table";
        return false;
    }

    for (uint16_t sectionIndex = 0; sectionIndex < sectionHeaderCount; ++sectionIndex)
    {
        const std::size_t sectionOffset =
            sectionHeaderOffset + static_cast<std::size_t>(sectionIndex) * sectionHeaderEntrySize;
        uint32_t sectionType = 0;
        uint32_t tableOffset = 0;
        uint32_t tableSize = 0;
        uint32_t stringTableIndex = 0;
        uint32_t entrySize = 0;
        if (!read32(image, sectionOffset + 4U, sectionType) || !read32(image, sectionOffset + 16U, tableOffset) ||
            !read32(image, sectionOffset + 20U, tableSize) || !read32(image, sectionOffset + 24U, stringTableIndex) ||
            !read32(image, sectionOffset + 36U, entrySize))
        {
            error = "Truncated ELF section header";
            return false;
        }
        if (sectionType != symbolTableSection && sectionType != dynamicSymbolTableSection)
        {
            continue;
        }
        if (entrySize < symbolEntrySize || tableSize % entrySize != 0U ||
            !rangeIsInside(image, tableOffset, tableSize) || stringTableIndex >= sectionHeaderCount)
        {
            error = "Invalid ELF symbol table";
            return false;
        }

        const std::size_t stringSectionOffset =
            sectionHeaderOffset + static_cast<std::size_t>(stringTableIndex) * sectionHeaderEntrySize;
        uint32_t stringTableOffset = 0;
        uint32_t stringTableSize = 0;
        if (!read32(image, stringSectionOffset + 16U, stringTableOffset) ||
            !read32(image, stringSectionOffset + 20U, stringTableSize) ||
            !rangeIsInside(image, stringTableOffset, stringTableSize))
        {
            error = "Invalid ELF symbol string table";
            return false;
        }

        for (uint32_t offset = 0; offset < tableSize; offset += entrySize)
        {
            const std::size_t symbolOffset = static_cast<std::size_t>(tableOffset) + offset;
            uint32_t nameOffset = 0;
            uint32_t address = 0;
            uint32_t size = 0;
            uint16_t symbolSectionIndex = 0;
            if (!read32(image, symbolOffset, nameOffset) || !read32(image, symbolOffset + 4U, address) ||
                !read32(image, symbolOffset + 8U, size) || !read16(image, symbolOffset + 14U, symbolSectionIndex))
            {
                error = "Truncated ELF symbol";
                return false;
            }
            const uint8_t symbolType = image[symbolOffset + 12U] & 0x0fU;
            if (symbolType != functionSymbol || symbolSectionIndex == 0U || nameOffset == 0U)
            {
                continue;
            }

            std::string name;
            if (!readString(image, stringTableOffset, stringTableSize, nameOffset, name))
            {
                error = "Invalid ELF symbol name";
                return false;
            }
            if (!name.empty())
            {
                symbols.push_back({address, size, std::move(name)});
            }
        }
    }
    return true;
}
} // namespace

namespace riscv32
{
ElfLoadResult loadElf(const std::vector<uint8_t>& image, Machine& machine)
{
    constexpr std::size_t elf32HeaderSize = 52;
    constexpr std::size_t programHeaderSize = 32;
    constexpr uint32_t loadableSegment = 1;

    if (image.size() < elf32HeaderSize)
    {
        return errorResult("ELF file is smaller than an ELF32 header");
    }
    if (image[0] != 0x7fU || image[1] != 'E' || image[2] != 'L' || image[3] != 'F')
    {
        return errorResult("Invalid ELF magic");
    }
    if (image[4] != 1U || image[5] != 1U || image[6] != 1U)
    {
        return errorResult("Only little-endian ELF32 version 1 files are supported");
    }

    uint16_t type = 0;
    uint16_t machineType = 0;
    uint32_t version = 0;
    uint32_t entryPoint = 0;
    uint32_t programHeaderOffset = 0;
    uint32_t sectionHeaderOffset = 0;
    uint16_t headerSize = 0;
    uint16_t programHeaderEntrySize = 0;
    uint16_t programHeaderCount = 0;
    uint16_t sectionHeaderEntrySize = 0;
    uint16_t sectionHeaderCount = 0;
    if (!read16(image, 16, type) || !read16(image, 18, machineType) || !read32(image, 20, version) ||
        !read32(image, 24, entryPoint) || !read32(image, 28, programHeaderOffset) ||
        !read32(image, 32, sectionHeaderOffset) || !read16(image, 40, headerSize) ||
        !read16(image, 42, programHeaderEntrySize) || !read16(image, 44, programHeaderCount) ||
        !read16(image, 46, sectionHeaderEntrySize) || !read16(image, 48, sectionHeaderCount))
    {
        return errorResult("Truncated ELF32 header");
    }
    if (type != 2U)
    {
        return errorResult("ELF file is not an executable");
    }
    if (machineType != 243U)
    {
        return errorResult("ELF machine is not RISC-V");
    }
    if (version != 1U || headerSize < elf32HeaderSize || programHeaderEntrySize < programHeaderSize)
    {
        return errorResult("Unsupported ELF32 header layout");
    }

    const uint64_t tableEnd =
        static_cast<uint64_t>(programHeaderOffset) + static_cast<uint64_t>(programHeaderEntrySize) * programHeaderCount;
    if (tableEnd > static_cast<uint64_t>(image.size()))
    {
        return errorResult("Program header table extends past the end of the ELF file");
    }

    ElfLoadResult result;
    result.entryPoint = entryPoint;
    for (uint16_t i = 0; i < programHeaderCount; ++i)
    {
        const std::size_t offset = programHeaderOffset + static_cast<std::size_t>(i) * programHeaderEntrySize;
        uint32_t segmentType = 0;
        uint32_t fileOffset = 0;
        uint32_t virtualAddress = 0;
        uint32_t fileSize = 0;
        uint32_t memorySize = 0;
        if (!read32(image, offset, segmentType) || !read32(image, offset + 4U, fileOffset) ||
            !read32(image, offset + 8U, virtualAddress) || !read32(image, offset + 16U, fileSize) ||
            !read32(image, offset + 20U, memorySize))
        {
            return errorResult("Truncated ELF program header");
        }
        if (segmentType != loadableSegment)
        {
            continue;
        }
        if (fileSize > memorySize)
        {
            return errorResult("ELF segment file size is larger than its memory size");
        }
        if (static_cast<uint64_t>(fileOffset) + fileSize > static_cast<uint64_t>(image.size()))
        {
            return errorResult("ELF segment extends past the end of the file");
        }
        if (fileSize > 0U && !machine.loadImage(virtualAddress, image.data() + fileOffset, fileSize))
        {
            return errorResult(machine.error());
        }
        if (memorySize > fileSize && !machine.zeroImage(virtualAddress + fileSize, memorySize - fileSize))
        {
            return errorResult(machine.error());
        }
        ++result.loadedSegments;
    }

    if (result.loadedSegments == 0U)
    {
        return errorResult("ELF file has no loadable segments");
    }

    if (!readFunctionSymbols(image, sectionHeaderOffset, sectionHeaderEntrySize, sectionHeaderCount,
                             result.functionSymbols, result.error))
    {
        result.loadedSegments = 0U;
        return result;
    }

    machine.reset(entryPoint);
    result.success = true;
    return result;
}

ElfLoadResult loadElfFile(const std::string& path, Machine& machine)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        return errorResult("Cannot open ELF file: " + path);
    }
    const std::vector<uint8_t> image{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (!stream.eof() && stream.fail())
    {
        return errorResult("Cannot read ELF file: " + path);
    }
    return loadElf(image, machine);
}
} // namespace riscv32
