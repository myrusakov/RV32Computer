#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace riscv32
{
class Machine;

struct ElfFunctionSymbol
{
    uint32_t address = 0;
    uint32_t size = 0;
    std::string name;
};

struct ElfLoadResult
{
    bool success = false;
    uint32_t entryPoint = 0;
    std::size_t loadedSegments = 0;
    std::vector<ElfFunctionSymbol> functionSymbols;
    std::string error;
};

ElfLoadResult loadElf(const std::vector<uint8_t>& image, Machine& machine);
ElfLoadResult loadElfFile(const std::string& path, Machine& machine);
} // namespace riscv32
