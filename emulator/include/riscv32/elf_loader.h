#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace riscv32
{
    class Machine;

    struct ElfLoadResult
    {
        bool success = false;
        uint32_t entryPoint = 0;
        std::size_t loadedSegments = 0;
        std::string error;
    };

    ElfLoadResult loadElf( const std::vector<uint8_t> & image, Machine & machine );
    ElfLoadResult loadElfFile( const std::string & path, Machine & machine );
}
