#include "riscv32/function_profiler.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <utility>

namespace
{
bool parseLengthPrefixedName(const std::string& name, std::size_t& offset, std::string& component)
{
    if (offset >= name.size() || std::isdigit(static_cast<unsigned char>(name[offset])) == 0)
    {
        return false;
    }

    std::size_t length = 0;
    while (offset < name.size() && std::isdigit(static_cast<unsigned char>(name[offset])) != 0)
    {
        const unsigned digit = static_cast<unsigned>(name[offset] - '0');
        if (length > (std::numeric_limits<std::size_t>::max() - digit) / 10U)
        {
            return false;
        }
        length = length * 10U + digit;
        ++offset;
    }
    if (length == 0U || offset > name.size() || name.size() - offset < length)
    {
        return false;
    }

    component = name.substr(offset, length);
    offset += length;
    return true;
}

std::string joinComponents(const std::vector<std::string>& components)
{
    std::string result;
    for (const std::string& component : components)
    {
        if (!result.empty())
        {
            result += "::";
        }
        result += component == "_GLOBAL__N_1" ? "(anonymous namespace)" : component;
    }
    return result;
}

std::string operatorName(const std::string& code)
{
    if (code == "nw")
    {
        return "operator new";
    }
    if (code == "na")
    {
        return "operator new[]";
    }
    if (code == "dl")
    {
        return "operator delete";
    }
    if (code == "da")
    {
        return "operator delete[]";
    }
    return {};
}
} // namespace

namespace riscv32
{
FunctionProfiler::FunctionProfiler(std::vector<ElfFunctionSymbol> symbols)
{
    symbols.erase(std::remove_if(symbols.begin(), symbols.end(), [](const ElfFunctionSymbol& symbol)
                                 { return symbol.name.empty() || symbol.size == 0U; }),
                  symbols.end());
    std::sort(symbols.begin(), symbols.end(),
              [](const ElfFunctionSymbol& lhs, const ElfFunctionSymbol& rhs)
              {
                  if (lhs.address != rhs.address)
                  {
                      return lhs.address < rhs.address;
                  }
                  if (lhs.size != rhs.size)
                  {
                      return lhs.size > rhs.size;
                  }
                  return lhs.name < rhs.name;
              });
    symbols.erase(std::unique(symbols.begin(), symbols.end(),
                              [](const ElfFunctionSymbol& lhs, const ElfFunctionSymbol& rhs)
                              { return lhs.address == rhs.address; }),
                  symbols.end());
    _symbols = std::move(symbols);
    _instructionCounts.resize(_symbols.size());
}

void FunctionProfiler::record(const uint32_t instructionAddress)
{
    ++_sampledInstructions;
    const auto after = std::upper_bound(_symbols.begin(), _symbols.end(), instructionAddress,
                                        [](const uint32_t address, const ElfFunctionSymbol& symbol)
                                        { return address < symbol.address; });
    if (after == _symbols.begin())
    {
        return;
    }

    const auto symbol = std::prev(after);
    if (instructionAddress - symbol->address >= symbol->size)
    {
        return;
    }

    const std::size_t index = static_cast<std::size_t>(std::distance(_symbols.begin(), symbol));
    ++_instructionCounts[index];
    ++_attributedInstructions;
}

std::size_t FunctionProfiler::symbolCount() const
{
    return _symbols.size();
}

uint64_t FunctionProfiler::sampledInstructions() const
{
    return _sampledInstructions;
}

uint64_t FunctionProfiler::attributedInstructions() const
{
    return _attributedInstructions;
}

uint64_t FunctionProfiler::unattributedInstructions() const
{
    return _sampledInstructions - _attributedInstructions;
}

std::vector<FunctionProfileEntry> FunctionProfiler::hottest(const std::size_t limit) const
{
    std::vector<FunctionProfileEntry> entries;
    entries.reserve(_symbols.size());
    for (std::size_t i = 0; i < _symbols.size(); ++i)
    {
        if (_instructionCounts[i] != 0U)
        {
            entries.push_back({_symbols[i], _instructionCounts[i]});
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const FunctionProfileEntry& lhs, const FunctionProfileEntry& rhs)
              {
                  if (lhs.instructions != rhs.instructions)
                  {
                      return lhs.instructions > rhs.instructions;
                  }
                  return lhs.symbol.address < rhs.symbol.address;
              });
    if (entries.size() > limit)
    {
        entries.resize(limit);
    }
    return entries;
}

std::string functionDisplayName(const std::string& symbolName)
{
    if (symbolName.size() < 3U || symbolName[0] != '_' || symbolName[1] != 'Z')
    {
        return symbolName;
    }

    std::size_t offset = 2U;
    if (offset < symbolName.size() && symbolName[offset] == 'L')
    {
        ++offset;
    }

    const std::string directOperator =
        offset + 2U <= symbolName.size() ? operatorName(symbolName.substr(offset, 2U)) : std::string{};
    if (!directOperator.empty())
    {
        return directOperator;
    }

    std::vector<std::string> components;
    if (offset < symbolName.size() && symbolName[offset] == 'N')
    {
        ++offset;
        while (offset < symbolName.size() &&
               (symbolName[offset] == 'K' || symbolName[offset] == 'V' || symbolName[offset] == 'r'))
        {
            ++offset;
        }

        while (offset < symbolName.size() && symbolName[offset] != 'E')
        {
            if (symbolName.compare(offset, 2U, "St") == 0)
            {
                components.emplace_back("std");
                offset += 2U;
                continue;
            }
            if (symbolName[offset] == 'L')
            {
                ++offset;
                continue;
            }
            if (symbolName[offset] == 'I')
            {
                break;
            }
            if (offset + 2U <= symbolName.size() && (symbolName[offset] == 'C' || symbolName[offset] == 'D') &&
                std::isdigit(static_cast<unsigned char>(symbolName[offset + 1U])) != 0 && !components.empty())
            {
                const bool destructor = symbolName[offset] == 'D';
                components.push_back((destructor ? "~" : "") + components.back());
                offset += 2U;
                continue;
            }

            std::string component;
            if (!parseLengthPrefixedName(symbolName, offset, component))
            {
                break;
            }
            components.push_back(std::move(component));
        }
    }
    else
    {
        std::string component;
        if (parseLengthPrefixedName(symbolName, offset, component))
        {
            components.push_back(std::move(component));
        }
    }

    const std::string result = joinComponents(components);
    return result.empty() ? symbolName : result;
}
} // namespace riscv32
