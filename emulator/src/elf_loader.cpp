#include "riscv32/elf_loader.h"

#include <fstream>
#include <iterator>
#include <limits>

#include "riscv32/machine.h"

namespace
{
    bool read16( const std::vector<uint8_t> & image, const std::size_t offset, uint16_t & value )
    {
        if ( offset > image.size() || image.size() - offset < 2U ) {
            return false;
        }
        value = static_cast<uint16_t>( image[offset] | ( static_cast<uint16_t>( image[offset + 1U] ) << 8U ) );
        return true;
    }

    bool read32( const std::vector<uint8_t> & image, const std::size_t offset, uint32_t & value )
    {
        if ( offset > image.size() || image.size() - offset < 4U ) {
            return false;
        }
        value = static_cast<uint32_t>( image[offset] ) | ( static_cast<uint32_t>( image[offset + 1U] ) << 8U ) | ( static_cast<uint32_t>( image[offset + 2U] ) << 16U )
                | ( static_cast<uint32_t>( image[offset + 3U] ) << 24U );
        return true;
    }

    riscv32::ElfLoadResult errorResult( const std::string & message )
    {
        riscv32::ElfLoadResult result;
        result.error = message;
        return result;
    }
}

namespace riscv32
{
    ElfLoadResult loadElf( const std::vector<uint8_t> & image, Machine & machine )
    {
        constexpr std::size_t elf32HeaderSize = 52;
        constexpr std::size_t programHeaderSize = 32;
        constexpr uint32_t loadableSegment = 1;

        if ( image.size() < elf32HeaderSize ) {
            return errorResult( "ELF file is smaller than an ELF32 header" );
        }
        if ( image[0] != 0x7fU || image[1] != 'E' || image[2] != 'L' || image[3] != 'F' ) {
            return errorResult( "Invalid ELF magic" );
        }
        if ( image[4] != 1U || image[5] != 1U || image[6] != 1U ) {
            return errorResult( "Only little-endian ELF32 version 1 files are supported" );
        }

        uint16_t type = 0;
        uint16_t machineType = 0;
        uint32_t version = 0;
        uint32_t entryPoint = 0;
        uint32_t programHeaderOffset = 0;
        uint16_t headerSize = 0;
        uint16_t programHeaderEntrySize = 0;
        uint16_t programHeaderCount = 0;
        if ( !read16( image, 16, type ) || !read16( image, 18, machineType ) || !read32( image, 20, version ) || !read32( image, 24, entryPoint )
             || !read32( image, 28, programHeaderOffset ) || !read16( image, 40, headerSize ) || !read16( image, 42, programHeaderEntrySize )
             || !read16( image, 44, programHeaderCount ) ) {
            return errorResult( "Truncated ELF32 header" );
        }
        if ( type != 2U ) {
            return errorResult( "ELF file is not an executable" );
        }
        if ( machineType != 243U ) {
            return errorResult( "ELF machine is not RISC-V" );
        }
        if ( version != 1U || headerSize < elf32HeaderSize || programHeaderEntrySize < programHeaderSize ) {
            return errorResult( "Unsupported ELF32 header layout" );
        }

        const uint64_t tableEnd = static_cast<uint64_t>( programHeaderOffset ) + static_cast<uint64_t>( programHeaderEntrySize ) * programHeaderCount;
        if ( tableEnd > image.size() ) {
            return errorResult( "Program header table extends past the end of the ELF file" );
        }

        ElfLoadResult result;
        result.entryPoint = entryPoint;
        for ( uint16_t i = 0; i < programHeaderCount; ++i ) {
            const std::size_t offset = programHeaderOffset + static_cast<std::size_t>( i ) * programHeaderEntrySize;
            uint32_t segmentType = 0;
            uint32_t fileOffset = 0;
            uint32_t virtualAddress = 0;
            uint32_t fileSize = 0;
            uint32_t memorySize = 0;
            if ( !read32( image, offset, segmentType ) || !read32( image, offset + 4U, fileOffset ) || !read32( image, offset + 8U, virtualAddress )
                 || !read32( image, offset + 16U, fileSize ) || !read32( image, offset + 20U, memorySize ) ) {
                return errorResult( "Truncated ELF program header" );
            }
            if ( segmentType != loadableSegment ) {
                continue;
            }
            if ( fileSize > memorySize ) {
                return errorResult( "ELF segment file size is larger than its memory size" );
            }
            if ( static_cast<uint64_t>( fileOffset ) + fileSize > image.size() ) {
                return errorResult( "ELF segment extends past the end of the file" );
            }
            if ( fileSize > 0U && !machine.loadImage( virtualAddress, image.data() + fileOffset, fileSize ) ) {
                return errorResult( machine.error() );
            }
            if ( memorySize > fileSize && !machine.zeroImage( virtualAddress + fileSize, memorySize - fileSize ) ) {
                return errorResult( machine.error() );
            }
            ++result.loadedSegments;
        }

        if ( result.loadedSegments == 0U ) {
            return errorResult( "ELF file has no loadable segments" );
        }

        machine.reset( entryPoint );
        result.success = true;
        return result;
    }

    ElfLoadResult loadElfFile( const std::string & path, Machine & machine )
    {
        std::ifstream stream( path, std::ios::binary );
        if ( !stream ) {
            return errorResult( "Cannot open ELF file: " + path );
        }
        const std::vector<uint8_t> image{ std::istreambuf_iterator<char>( stream ), std::istreambuf_iterator<char>() };
        if ( !stream.eof() && stream.fail() ) {
            return errorResult( "Cannot read ELF file: " + path );
        }
        return loadElf( image, machine );
    }
}
