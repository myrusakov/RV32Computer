#include "riscv32/display_window.h"
#include "riscv32/elf_loader.h"
#include "riscv32/machine.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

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
    bool turbo = false;
    bool showWindow = false;
    std::string statsJsonPath;
    std::string framebufferDumpPath;
};

void printUsage(const char* executable)
{
    std::cerr << "Usage: " << executable
              << " <program.elf> [--mhz N|unlimited] [--ram-mib N] [--max-instructions N] [--enable-m] [--stats]"
                 " [--stats-json FILE] [--framebuffer-dump FILE] [--window] [--turbo]\n";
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
        else if (argument == "--turbo")
        {
            options.turbo = true;
        }
        else if (argument == "--window")
        {
            options.showWindow = true;
        }
        else if (argument == "--stats-json" && i + 1 < argc)
        {
            options.statsJsonPath = argv[++i];
            if (options.statsJsonPath.empty())
            {
                return false;
            }
        }
        else if (argument == "--framebuffer-dump" && i + 1 < argc)
        {
            options.framebufferDumpPath = argv[++i];
            if (options.framebufferDumpPath.empty())
            {
                return false;
            }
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

double ratio(const uint64_t numerator, const uint64_t denominator)
{
    return denominator == 0U ? 0.0 : static_cast<double>(numerator) / static_cast<double>(denominator);
}

void writeJsonString(std::ostream& output, const std::string& value)
{
    output.put('"');
    for (const unsigned char character : value)
    {
        switch (character)
        {
        case '"':
            output << "\\\"";
            break;
        case '\\':
            output << "\\\\";
            break;
        case '\b':
            output << "\\b";
            break;
        case '\f':
            output << "\\f";
            break;
        case '\n':
            output << "\\n";
            break;
        case '\r':
            output << "\\r";
            break;
        case '\t':
            output << "\\t";
            break;
        default:
            if (character < 0x20U)
            {
                output << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(character)
                       << std::dec << std::setfill(' ');
            }
            else
            {
                output.put(static_cast<char>(character));
            }
            break;
        }
    }
    output.put('"');
}

void printStatistics(const riscv32::Machine& machine, const Options& options, const double wallSeconds,
                     const char* stopReason)
{
    const riscv32::Statistics& stats = machine.statistics();
    const double virtualSeconds = options.clockHz == 0U ? 0.0 : ratio(stats.cycles, options.clockHz);

    std::cerr << "\nstop=" << stopReason << " pc=0x" << std::hex << std::setw(8) << std::setfill('0')
              << machine.programCounter() << std::dec << std::setfill(' ') << "\n"
              << "instructions=" << stats.instructions << " cycles=" << stats.cycles
              << " cpi=" << ratio(stats.cycles, stats.instructions) << " fetches=" << stats.instructionFetches
              << " loads=" << stats.loads << " stores=" << stats.stores << " mmio_reads=" << stats.mmioReads
              << " mmio_writes=" << stats.mmioWrites << " framebuffer_reads=" << stats.framebufferReads
              << " framebuffer_writes=" << stats.framebufferWrites
              << " framebuffer_read_bytes=" << stats.framebufferReadBytes
              << " framebuffer_written_bytes=" << stats.framebufferWrittenBytes
              << " keyboard_events=" << stats.keyboardEvents
              << " keyboard_events_dropped=" << stats.keyboardEventsDropped << " mouse_events=" << stats.mouseEvents
              << " branches=" << stats.branches << " branches_taken=" << stats.branchesTaken;
    if (options.clockHz != 0U)
    {
        std::cerr << " virtual_seconds=" << virtualSeconds;
    }
    std::cerr << " wall_seconds=" << wallSeconds << " wall_mips="
              << (wallSeconds > 0.0 ? static_cast<double>(stats.instructions) / wallSeconds / 1000000.0 : 0.0)
              << "\ninstruction_mix:\n";

    for (std::size_t i = 0; i < stats.instructionCounts.size(); ++i)
    {
        const uint64_t count = stats.instructionCounts[i];
        if (count == 0U)
        {
            continue;
        }
        const auto kind = static_cast<riscv32::InstructionKind>(i);
        std::cerr << "  " << std::left << std::setw(8) << riscv32::instructionKindName(kind) << std::right
                  << std::setw(12) << count << std::setw(9) << std::fixed << std::setprecision(2)
                  << 100.0 * ratio(count, stats.instructions) << "%\n";
    }
    std::cerr << std::defaultfloat;
}

bool writeStatisticsJson(const std::string& path, const riscv32::Machine& machine, const Options& options,
                         const double wallSeconds, const char* stopReason, std::string& error)
{
    std::ofstream output(path, std::ios::out | std::ios::trunc);
    if (!output)
    {
        error = "Cannot open statistics file: " + path;
        return false;
    }

    const riscv32::Statistics& stats = machine.statistics();
    output << std::setprecision(17) << "{\n  \"schema_version\": 1,\n  \"program\": ";
    writeJsonString(output, options.elfPath);
    output << ",\n  \"configuration\": {\n    \"clock_hz\": " << options.clockHz
           << ",\n    \"ram_bytes\": " << options.ramSize << ",\n    \"max_instructions\": " << options.maxInstructions
           << ",\n    \"m_extension\": " << (options.enableM ? "true" : "false")
           << ",\n    \"turbo\": " << (options.turbo ? "true" : "false")
           << ",\n    \"window\": " << (options.showWindow ? "true" : "false")
           << ",\n    \"realtime_pacing\": " << (options.clockHz != 0U && !options.turbo ? "true" : "false")
           << "\n  },\n  \"stop\": {\n    \"reason\": ";
    writeJsonString(output, stopReason);
    output << ",\n    \"program_counter\": " << machine.programCounter() << ",\n    \"error\": ";
    writeJsonString(output, machine.error());
    output << "\n  },\n  \"summary\": {\n    \"instructions\": " << stats.instructions
           << ",\n    \"cycles\": " << stats.cycles << ",\n    \"cpi\": " << ratio(stats.cycles, stats.instructions)
           << ",\n    \"virtual_seconds\": ";
    if (options.clockHz == 0U)
    {
        output << "null";
    }
    else
    {
        output << ratio(stats.cycles, options.clockHz);
    }
    output << ",\n    \"wall_seconds\": " << wallSeconds << ",\n    \"wall_mips\": "
           << (wallSeconds > 0.0 ? static_cast<double>(stats.instructions) / wallSeconds / 1000000.0 : 0.0)
           << "\n  },\n  \"memory\": {\n    \"instruction_fetches\": " << stats.instructionFetches
           << ",\n    \"loads\": " << stats.loads << ",\n    \"stores\": " << stats.stores
           << ",\n    \"mmio_reads\": " << stats.mmioReads << ",\n    \"mmio_writes\": " << stats.mmioWrites
           << ",\n    \"framebuffer_reads\": " << stats.framebufferReads
           << ",\n    \"framebuffer_writes\": " << stats.framebufferWrites
           << ",\n    \"framebuffer_read_bytes\": " << stats.framebufferReadBytes
           << ",\n    \"framebuffer_written_bytes\": " << stats.framebufferWrittenBytes
           << "\n  },\n  \"input\": {\n    \"keyboard_events\": " << stats.keyboardEvents
           << ",\n    \"keyboard_events_dropped\": " << stats.keyboardEventsDropped
           << ",\n    \"mouse_events\": " << stats.mouseEvents
           << "\n  },\n  \"branches\": {\n    \"total\": " << stats.branches
           << ",\n    \"taken\": " << stats.branchesTaken
           << ",\n    \"not_taken\": " << stats.branches - stats.branchesTaken
           << ",\n    \"taken_ratio\": " << ratio(stats.branchesTaken, stats.branches)
           << "\n  },\n  \"instruction_counts\": {\n";

    for (std::size_t i = 0; i < stats.instructionCounts.size(); ++i)
    {
        const auto kind = static_cast<riscv32::InstructionKind>(i);
        output << "    \"" << riscv32::instructionKindName(kind) << "\": " << stats.instructionCounts[i]
               << (i + 1U == stats.instructionCounts.size() ? "\n" : ",\n");
    }
    output << "  }\n}\n";

    if (!output)
    {
        error = "Cannot write statistics file: " + path;
        return false;
    }
    return true;
}

bool writeFramebufferPpm(const std::string& path, const riscv32::Machine& machine, std::string& error)
{
    std::ofstream output(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!output)
    {
        error = "Cannot open framebuffer dump: " + path;
        return false;
    }

    output << "P6\n" << riscv32::FRAMEBUFFER_WIDTH << ' ' << riscv32::FRAMEBUFFER_HEIGHT << "\n255\n";
    std::vector<uint8_t> rgb;
    rgb.reserve(riscv32::FRAMEBUFFER_SIZE * 3U);
    for (const uint8_t paletteIndex : machine.framebuffer())
    {
        const uint32_t color = machine.paletteColor(paletteIndex);
        rgb.push_back(static_cast<uint8_t>(color >> 16U));
        rgb.push_back(static_cast<uint8_t>(color >> 8U));
        rgb.push_back(static_cast<uint8_t>(color));
    }
    output.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));

    if (!output)
    {
        error = "Cannot write framebuffer dump: " + path;
        return false;
    }
    return true;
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

    riscv32::Machine machine(options.ramSize, options.enableM, options.clockHz);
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

    riscv32::DisplayWindow displayWindow;
    bool windowOpen = false;
    bool stoppedByWindow = false;
    if (options.showWindow)
    {
        std::string error;
        if (!displayWindow.open(machine, error))
        {
            std::cerr << error << '\n';
            return 5;
        }
        windowOpen = displayWindow.update(machine, true);
        stoppedByWindow = !windowOpen;
    }

    const uint64_t pacingClockHz = options.turbo ? 0U : options.clockHz;
    const ClockResolutionGuard clockResolution(pacingClockHz != 0U);
    const auto start = std::chrono::steady_clock::now();
    uint64_t executed = 0;
    while (!stoppedByWindow && executed < options.maxInstructions && machine.step())
    {
        ++executed;
        if (windowOpen && executed % PACING_BATCH_INSTRUCTIONS == 0U && !displayWindow.update(machine))
        {
            windowOpen = false;
            stoppedByWindow = true;
            break;
        }
        if (pacingClockHz != 0U && executed % PACING_BATCH_INSTRUCTIONS == 0U)
        {
            waitForVirtualTime(start, machine.statistics().cycles, pacingClockHz);
        }
    }

    if (windowOpen && !displayWindow.update(machine, true))
    {
        windowOpen = false;
        stoppedByWindow = machine.stopReason() == riscv32::StopReason::none;
    }

    // Programs shorter than one pacing batch still need to observe their virtual execution time.
    if (!stoppedByWindow)
    {
        waitForVirtualTime(start, machine.statistics().cycles, pacingClockHz);
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const char* effectiveStopReason = stoppedByWindow ? "window closed" : stopReasonName(machine.stopReason());
    if (options.printStats)
    {
        printStatistics(machine, options, elapsed, effectiveStopReason);
    }

    if (!options.statsJsonPath.empty())
    {
        std::string error;
        if (!writeStatisticsJson(options.statsJsonPath, machine, options, elapsed, effectiveStopReason, error))
        {
            std::cerr << error << '\n';
            return 4;
        }
    }

    if (!options.framebufferDumpPath.empty())
    {
        std::string error;
        if (!writeFramebufferPpm(options.framebufferDumpPath, machine, error))
        {
            std::cerr << error << '\n';
            return 4;
        }
    }

    int exitCode = 0;
    if (stoppedByWindow)
    {
        std::cerr << "Framebuffer window closed\n";
    }
    else if (machine.stopReason() == riscv32::StopReason::fault)
    {
        std::cerr << "Emulator fault: " << machine.error() << '\n';
        exitCode = 2;
    }
    else if (machine.stopReason() == riscv32::StopReason::none)
    {
        std::cerr << "Instruction limit reached\n";
        exitCode = 3;
    }

    if (windowOpen)
    {
        displayWindow.showStopped();
        while (displayWindow.update(machine, true))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
    return exitCode;
}
