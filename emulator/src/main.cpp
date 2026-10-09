#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <thread>

#include "riscv32/elf_loader.h"
#include "riscv32/machine.h"

namespace
{
    struct Options
    {
        std::string elfPath;
        uint64_t clockHz = 0;
        uint64_t maxInstructions = std::numeric_limits<uint64_t>::max();
        std::size_t ramSize = riscv32::DEFAULT_RAM_SIZE;
        bool enableM = false;
        bool printStats = false;
    };

    void printUsage( const char * executable )
    {
        std::cerr << "Usage: " << executable << " <program.elf> [--mhz unlimited|5|10|25|50] [--ram-mib N] [--max-instructions N] [--enable-m] [--stats]\n";
    }

    bool parseUnsigned( const std::string & text, uint64_t & value )
    {
        try {
            std::size_t consumed = 0;
            value = std::stoull( text, &consumed, 10 );
            return consumed == text.size();
        }
        catch ( const std::exception & ) {
            return false;
        }
    }

    bool parseOptions( const int argc, char ** argv, Options & options )
    {
        if ( argc < 2 ) {
            return false;
        }
        options.elfPath = argv[1];
        for ( int i = 2; i < argc; ++i ) {
            const std::string argument = argv[i];
            if ( argument == "--enable-m" ) {
                options.enableM = true;
            }
            else if ( argument == "--stats" ) {
                options.printStats = true;
            }
            else if ( argument == "--mhz" && i + 1 < argc ) {
                const std::string speed = argv[++i];
                if ( speed == "unlimited" ) {
                    options.clockHz = 0;
                }
                else {
                    uint64_t mhz = 0;
                    if ( !parseUnsigned( speed, mhz ) || ( mhz != 5U && mhz != 10U && mhz != 25U && mhz != 50U ) ) {
                        return false;
                    }
                    options.clockHz = mhz * 1000000U;
                }
            }
            else if ( argument == "--ram-mib" && i + 1 < argc ) {
                uint64_t ramMib = 0;
                if ( !parseUnsigned( argv[++i], ramMib ) || ramMib == 0U || ramMib > 2047U ) {
                    return false;
                }
                options.ramSize = static_cast<std::size_t>( ramMib * 1024U * 1024U );
            }
            else if ( argument == "--max-instructions" && i + 1 < argc ) {
                if ( !parseUnsigned( argv[++i], options.maxInstructions ) || options.maxInstructions == 0U ) {
                    return false;
                }
            }
            else {
                return false;
            }
        }
        return true;
    }

    const char * stopReasonName( const riscv32::StopReason reason )
    {
        switch ( reason ) {
        case riscv32::StopReason::ecall:
            return "ECALL";
        case riscv32::StopReason::ebreak:
            return "EBREAK";
        case riscv32::StopReason::fault:
            return "fault";
        case riscv32::StopReason::none:
            return "instruction limit";
        }
        return "unknown";
    }
}

int main( const int argc, char ** argv )
{
    if ( argc == 2 && ( std::string( argv[1] ) == "--help" || std::string( argv[1] ) == "-h" ) ) {
        printUsage( argv[0] );
        return 0;
    }

    Options options;
    if ( !parseOptions( argc, argv, options ) ) {
        printUsage( argv[0] );
        return 1;
    }

    riscv32::Machine machine( options.ramSize, options.enableM );
    machine.setUartOutput( []( const uint8_t byte ) {
        std::cout.put( static_cast<char>( byte ) );
        std::cout.flush();
    } );

    const riscv32::ElfLoadResult loadResult = riscv32::loadElfFile( options.elfPath, machine );
    if ( !loadResult.success ) {
        std::cerr << "ELF load failed: " << loadResult.error << '\n';
        return 2;
    }

    const auto start = std::chrono::steady_clock::now();
    uint64_t executed = 0;
    while ( executed < options.maxInstructions && machine.step() ) {
        ++executed;
        if ( options.clockHz != 0U && ( executed & 0x3fffU ) == 0U ) {
            const auto virtualElapsed = std::chrono::duration<double>( static_cast<double>( machine.statistics().cycles ) / static_cast<double>( options.clockHz ) );
            const auto target = start + std::chrono::duration_cast<std::chrono::steady_clock::duration>( virtualElapsed );
            std::this_thread::sleep_until( target );
        }
    }
    if ( machine.stopReason() != riscv32::StopReason::none ) {
        ++executed;
    }

    const auto elapsed = std::chrono::duration<double>( std::chrono::steady_clock::now() - start ).count();
    if ( options.printStats ) {
        const riscv32::Statistics & stats = machine.statistics();
        std::cerr << "\nstop=" << stopReasonName( machine.stopReason() ) << " pc=0x" << std::hex << std::setw( 8 ) << std::setfill( '0' ) << machine.programCounter()
                  << std::dec << "\n"
                  << "instructions=" << stats.instructions << " cycles=" << stats.cycles << " fetches=" << stats.instructionFetches << " loads=" << stats.loads
                  << " stores=" << stats.stores << " mmio_reads=" << stats.mmioReads << " mmio_writes=" << stats.mmioWrites << " elapsed_seconds=" << elapsed << '\n';
    }

    if ( machine.stopReason() == riscv32::StopReason::fault ) {
        std::cerr << "Emulator fault: " << machine.error() << '\n';
        return 2;
    }
    if ( machine.stopReason() == riscv32::StopReason::none ) {
        std::cerr << "Instruction limit reached\n";
        return 3;
    }
    return 0;
}
