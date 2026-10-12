#pragma once

#include "riscv32/elf_loader.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace riscv32
{
struct FunctionProfileEntry
{
    ElfFunctionSymbol symbol;
    uint64_t instructions = 0;
};

class FunctionProfiler
{
  public:
    explicit FunctionProfiler(std::vector<ElfFunctionSymbol> symbols);

    void record(uint32_t instructionAddress);

    std::size_t symbolCount() const;
    uint64_t sampledInstructions() const;
    uint64_t attributedInstructions() const;
    uint64_t unattributedInstructions() const;
    std::vector<FunctionProfileEntry> hottest(std::size_t limit) const;

  private:
    std::vector<ElfFunctionSymbol> _symbols;
    std::vector<uint64_t> _instructionCounts;
    uint64_t _sampledInstructions = 0;
    uint64_t _attributedInstructions = 0;
};

std::string functionDisplayName(const std::string& symbolName);
} // namespace riscv32
