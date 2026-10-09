#include "riscv32/elf_loader.h"
#include "riscv32/machine.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// clang-format off: timeapi.h requires the Windows base types.
#include <windows.h>
#include <timeapi.h>
// clang-format on
#endif

namespace
{
constexpr uint64_t HERTZ_PER_MHZ = 1000000U;
constexpr uint64_t PACING_BATCH_INSTRUCTIONS = 0x4000U;
constexpr auto SLEEP_RESERVE = std::chrono::milliseconds(2);

class ClockResolutionGuard
{
  public:
    explicit ClockResolutionGuard(const bool enabled)
    {
#ifdef _WIN32
        _active = enabled && timeBeginPeriod(1U) == TIMERR_NOERROR;
#else
        static_cast<void>(enabled);
#endif
    }

    ~ClockResolutionGuard()
    {
#ifdef _WIN32
        if (_active)
        {
            timeEndPeriod(1U);
        }
#endif
    }

    ClockResolutionGuard(const ClockResolutionGuard&) = delete;
    ClockResolutionGuard& operator=(const ClockResolutionGuard&) = delete;

  private:
    bool _active = false;
};

struct Options
{
    std::string elfPath;
    uint64_t clockHz = 0;
    uint64_t maxInstructions = std::numeric_limits<uint64_t>::max();
    std::size_t ramSize = riscv32::DEFAULT_RAM_SIZE;
    bool enableM = false;
    bool printStats = false;
};

void printUsage(const char* executable)
{
    std::cerr << "Usage: " << executable
              << " <program.elf> [--mhz N|unlimited] [--ram-mib N] [--max-instructions N] [--enable-m] [--stats]\n";
}

bool parseUnsigned(const std::string& text, uint64_t& value)
{
    try
    {
        std::size_t consumed = 0;
        value = std::stoull(text, &consumed, 10);
        return consumed == text.size();
    }
    catch (const std::exception&)
    {
        return false;
    }
}

bool parseOptions(const int argc, char** argv, Options& options)
{
    if (argc < 2)
    {
        return false;
    }
    options.elfPath = argv[1];
    for (int i = 2; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument == "--enable-m")
        {
            options.enableM = true;
        }
        else if (argument == "--stats")
        {
            options.printStats = true;
        }
        else if (argument == "--mhz" && i + 1 < argc)
        {
            const std::string speed = argv[++i];
            if (speed == "unlimited")
            {
                options.clockHz = 0;
            }
            else
            {
                uint64_t mhz = 0;
                if (!parseUnsigned(speed, mhz) || mhz == 0U ||
                    mhz > std::numeric_limits<uint64_t>::max() / HERTZ_PER_MHZ)
                {
                    return false;
                }
                options.clockHz = mhz * HERTZ_PER_MHZ;
            }
        }
        else if (argument == "--ram-mib" && i + 1 < argc)
        {
            uint64_t ramMib = 0;
            if (!parseUnsigned(argv[++i], ramMib) || ramMib == 0U || ramMib > 2047U)
            {
                return false;
            }
            options.ramSize = ramMib * 1024U * 1024U;
        }
        else if (argument == "--max-instructions" && i + 1 < argc)
        {
            if (!parseUnsigned(argv[++i], options.maxInstructions) || options.maxInstructions == 0U)
            {
                return false;
            }
        }
        else
        {
            return false;
        }
    }
    return true;
}

const char* stopReasonName(const riscv32::StopReason reason)
{
    switch (reason)
    {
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

void waitForVirtualTime(const std::chrono::steady_clock::time_point& start, const uint64_t cycles,
                        const uint64_t clockHz)
{
    if (clockHz == 0U)
    {
        return;
    }

    const auto virtualElapsed =
        std::chrono::duration<double>(static_cast<double>(cycles) / static_cast<double>(clockHz));
    const auto target = start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(virtualElapsed);

    while (true)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now >= target)
        {
            return;
        }

        const auto remaining = target - now;
        if (remaining > SLEEP_RESERVE)
        {
            std::this_thread::sleep_for(remaining - SLEEP_RESERVE);
        }
        else
        {
            // A short busy wait avoids the coarse scheduling granularity of desktop operating systems.
            while (std::chrono::steady_clock::now() < target)
            {
            }
            return;
        }
    }
}
} // namespace

int main(const int argc, char** argv)
{
    if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h"))
    {
        printUsage(argv[0]);
        return 0;
    }

    Options options;
    if (!parseOptions(argc, argv, options))
    {
        printUsage(argv[0]);
        return 1;
    }

    riscv32::Machine machine(options.ramSize, options.enableM);
    machine.setUartOutput(
        [](const uint8_t byte)
        {
            std::cout.put(static_cast<char>(byte));
            std::cout.flush();
        });

    const riscv32::ElfLoadResult loadResult = riscv32::loadElfFile(options.elfPath, machine);
    if (!loadResult.success)
    {
        std::cerr << "ELF load failed: " << loadResult.error << '\n';
        return 2;
    }

    const ClockResolutionGuard clockResolution(options.clockHz != 0U);
    const auto start = std::chrono::steady_clock::now();
    uint64_t executed = 0;
    while (executed < options.maxInstructions && machine.step())
    {
        ++executed;
        if (options.clockHz != 0U && executed % PACING_BATCH_INSTRUCTIONS == 0U)
        {
            waitForVirtualTime(start, machine.statistics().cycles, options.clockHz);
        }
    }

    // Programs shorter than one pacing batch still need to observe their virtual execution time.
    waitForVirtualTime(start, machine.statistics().cycles, options.clockHz);

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (options.printStats)
    {
        const riscv32::Statistics& stats = machine.statistics();
        std::cerr << "\nstop=" << stopReasonName(machine.stopReason()) << " pc=0x" << std::hex << std::setw(8)
                  << std::setfill('0') << machine.programCounter() << std::dec << "\n"
                  << "instructions=" << stats.instructions << " cycles=" << stats.cycles
                  << " fetches=" << stats.instructionFetches << " loads=" << stats.loads << " stores=" << stats.stores
                  << " mmio_reads=" << stats.mmioReads << " mmio_writes=" << stats.mmioWrites
                  << " elapsed_seconds=" << elapsed << '\n';
    }

    if (machine.stopReason() == riscv32::StopReason::fault)
    {
        std::cerr << "Emulator fault: " << machine.error() << '\n';
        return 2;
    }
    if (machine.stopReason() == riscv32::StopReason::none)
    {
        std::cerr << "Instruction limit reached\n";
        return 3;
    }
    return 0;
}
