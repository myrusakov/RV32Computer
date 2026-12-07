#include "riscv32/audio_output.h"
#include "riscv32/display_window.h"
#include "riscv32/elf_loader.h"
#include "riscv32/function_profiler.h"
#include "riscv32/machine.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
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
constexpr uint64_t PACING_BATCH_CYCLES = 0x4000U;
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
    uint64_t maxFrames = std::numeric_limits<uint64_t>::max();
    std::size_t ramSize = riscv32::DEFAULT_RAM_SIZE;
    bool enableM = false;
    bool printStats = false;
    bool turbo = false;
    bool showWindow = false;
    bool closeWindowOnExit = false;
    bool profile = false;
    std::size_t profileTop = 20U;
    std::string statsJsonPath;
    std::string framebufferDumpPath;
    std::string diskImagePath;
    std::string inputReplayPath;
    bool diskWriteback = false;
};

void printUsage(const char* executable)
{
    std::cerr << "Usage: " << executable
              << " <program.elf> [--mhz N|unlimited] [--ram-mib N] [--max-instructions N] [--enable-m] [--stats]"
                 " [--max-frames N] [--stats-json FILE] [--framebuffer-dump FILE] [--disk FILE]"
                 " [--disk-writeback] [--window] [--close-on-exit] [--input-replay FILE]"
                 " [--turbo] [--profile] [--profile-top N]\n";
}

bool parseUnsigned(const std::string& text, uint64_t& value)
{
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
    {
        return false;
    }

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
        else if (argument == "--close-on-exit")
        {
            options.closeWindowOnExit = true;
        }
        else if (argument == "--input-replay" && i + 1 < argc)
        {
            options.inputReplayPath = argv[++i];
            if (options.inputReplayPath.empty())
            {
                return false;
            }
        }
        else if (argument == "--profile")
        {
            options.profile = true;
        }
        else if (argument == "--profile-top" && i + 1 < argc)
        {
            uint64_t profileTop = 0;
            if (!parseUnsigned(argv[++i], profileTop) || profileTop == 0U ||
                profileTop > std::numeric_limits<std::size_t>::max())
            {
                return false;
            }
            options.profile = true;
            options.profileTop = static_cast<std::size_t>(profileTop);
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
        else if (argument == "--disk" && i + 1 < argc)
        {
            options.diskImagePath = argv[++i];
            if (options.diskImagePath.empty())
            {
                return false;
            }
        }
        else if (argument == "--disk-writeback")
        {
            options.diskWriteback = true;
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
        else if (argument == "--max-frames" && i + 1 < argc)
        {
            if (!parseUnsigned(argv[++i], options.maxFrames) || options.maxFrames == 0U)
            {
                return false;
            }
        }
        else
        {
            return false;
        }
    }
    return !options.diskWriteback || !options.diskImagePath.empty();
}

struct ReplayEvent
{
    uint64_t cycle = 0;
    std::optional<uint16_t> key;
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t buttons = 0;

    void deliver(riscv32::Machine& machine) const
    {
        if (key.has_value())
        {
            machine.pushKeyEvent(*key, true);
            machine.pushKeyEvent(*key, false);
        }
        else
        {
            machine.setMouseState(x, y, buttons);
        }
    }
};

bool readInputReplay(const std::string& path, std::vector<ReplayEvent>& events)
{
    std::ifstream input(path);
    if (!input)
    {
        std::cerr << "Cannot open input replay: " << path << '\n';
        return false;
    }

    std::size_t lineNumber = 0;
    for (std::string line; std::getline(input, line);)
    {
        ++lineNumber;
        std::istringstream fields(line.substr(0, line.find('#')));
        std::string cycle;
        if (!(fields >> cycle))
        {
            continue;
        }

        ReplayEvent event;
        std::string kind;
        std::string first;
        uint64_t value = 0;
        bool valid = parseUnsigned(cycle, event.cycle) && (events.empty() || event.cycle > events.back().cycle) &&
                     (fields >> kind >> first) && parseUnsigned(first, value);
        if (valid && kind == "key" && value > 0 && value <= 255)
        {
            event.key = static_cast<uint16_t>(value);
        }
        else if (valid && kind == "mouse")
        {
            std::string y;
            std::string buttons;
            uint64_t yValue = 0;
            uint64_t buttonsValue = 0;
            valid = value < riscv32::FRAMEBUFFER_WIDTH && (fields >> y >> buttons) && parseUnsigned(y, yValue) &&
                    yValue < riscv32::FRAMEBUFFER_HEIGHT && parseUnsigned(buttons, buttonsValue) && buttonsValue <= 31U;
            event.x = static_cast<uint32_t>(value);
            event.y = static_cast<uint32_t>(yValue);
            event.buttons = static_cast<uint32_t>(buttonsValue);
        }
        else
        {
            valid = false;
        }

        std::string extra;
        if (!valid || (fields >> extra))
        {
            std::cerr << "Invalid input replay event at " << path << ':' << lineNumber << '\n';
            return false;
        }
        events.push_back(event);
    }
    return !input.bad();
}

bool readDiskImage(const std::string& path, std::vector<uint8_t>& image, std::string& error)
{
    std::ifstream input(path, std::ios::in | std::ios::binary);
    if (!input)
    {
        error = "Cannot open disk image: " + path;
        return false;
    }

    image.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    if (!input.eof() && input.fail())
    {
        error = "Cannot read disk image: " + path;
        return false;
    }
    if (image.empty())
    {
        error = "Disk image is empty: " + path;
        return false;
    }
    return true;
}

bool writeDiskImage(const std::string& path, const std::vector<uint8_t>& image, std::string& error)
{
    std::ofstream output(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!output)
    {
        error = "Cannot open disk image for writing: " + path;
        return false;
    }

    output.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    if (!output)
    {
        error = "Cannot write disk image: " + path;
        return false;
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

struct SampleSummary
{
    uint64_t total = 0;
    uint64_t minimum = 0;
    uint64_t percentile95 = 0;
    uint64_t maximum = 0;
    double average = 0.0;
};

SampleSummary summarizeSamples(const std::vector<uint64_t>& samples)
{
    SampleSummary summary;
    if (samples.empty())
    {
        return summary;
    }

    summary.minimum = samples.front();
    summary.maximum = samples.front();
    for (const uint64_t sample : samples)
    {
        summary.total += sample;
        summary.minimum = std::min(summary.minimum, sample);
        summary.maximum = std::max(summary.maximum, sample);
    }
    summary.average = ratio(summary.total, samples.size());

    std::vector<uint64_t> ordered = samples;
    std::sort(ordered.begin(), ordered.end());
    const std::size_t percentileRank = (ordered.size() * 95U + 99U) / 100U;
    summary.percentile95 = ordered[percentileRank - 1U];
    return summary;
}

double estimatedFramesPerSecond(const uint64_t clockHz, const SampleSummary& cycles, const uint64_t frameCount)
{
    return cycles.total == 0U
               ? 0.0
               : static_cast<double>(clockHz) * static_cast<double>(frameCount) / static_cast<double>(cycles.total);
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

void printSection(std::ostream& output, const std::string& title)
{
    output << '\n' << title << '\n' << std::string(title.size(), '-') << '\n';
}

template <typename Value> void printMetric(std::ostream& output, const char* label, const Value& value)
{
    output << "  " << std::left << std::setw(30) << label << std::right << value << '\n';
}

void printStatistics(const riscv32::Machine& machine, const Options& options, const double wallSeconds,
                     const char* stopReason)
{
    const riscv32::Statistics& stats = machine.statistics();
    const double virtualSeconds = options.clockHz == 0U ? 0.0 : ratio(stats.cycles, options.clockHz);
    const SampleSummary frameInstructions = summarizeSamples(stats.frameInstructions);
    const SampleSummary frameCycles = summarizeSamples(stats.frameCycles);

    std::ostream& output = std::cout;
    printSection(output, "Run summary");
    printMetric(output, "Stop reason", stopReason);
    output << "  " << std::left << std::setw(30) << "Program counter" << std::right << "0x" << std::hex << std::setw(8)
           << std::setfill('0') << machine.programCounter() << std::dec << std::setfill(' ') << '\n';
    printMetric(output, "Instructions", stats.instructions);
    printMetric(output, "Cycles", stats.cycles);
    output << std::fixed << std::setprecision(2);
    printMetric(output, "Active CPI", ratio(stats.cycles - stats.idleCycles, stats.instructions));
    if (stats.idleCycles != 0U)
    {
        printMetric(output, "Effective CPI with idle", ratio(stats.cycles, stats.instructions));
    }
    if (options.clockHz != 0U)
    {
        output << std::setprecision(6);
        printMetric(output, "Virtual seconds", virtualSeconds);
    }
    output << std::setprecision(6);
    printMetric(output, "Wall seconds", wallSeconds);
    output << std::setprecision(3);
    printMetric(output, "Host MIPS",
                wallSeconds > 0.0 ? static_cast<double>(stats.instructions) / wallSeconds / 1000000.0 : 0.0);
    output << std::defaultfloat;

    if (stats.machineTimerInterrupts != 0U || stats.machineExternalInterrupts != 0U || stats.idleCycles != 0U)
    {
        printSection(output, "Interrupts and idle");
        printMetric(output, "Machine timer interrupts", stats.machineTimerInterrupts);
        printMetric(output, "Machine external interrupts", stats.machineExternalInterrupts);
        printMetric(output, "WFI idle cycles", stats.idleCycles);
        output << std::fixed << std::setprecision(2);
        printMetric(output, "Idle percent", 100.0 * ratio(stats.idleCycles, stats.cycles));
        output << std::defaultfloat;
    }

    printSection(output, "CPU and memory");
    printMetric(output, "Instruction fetches", stats.instructionFetches);
    printMetric(output, "Loads", stats.loads);
    printMetric(output, "Stores", stats.stores);
    printMetric(output, "MMIO reads", stats.mmioReads);
    printMetric(output, "MMIO writes", stats.mmioWrites);
    printMetric(output, "Framebuffer reads", stats.framebufferReads);
    printMetric(output, "Framebuffer writes", stats.framebufferWrites);
    printMetric(output, "Framebuffer bytes read", stats.framebufferReadBytes);
    printMetric(output, "Framebuffer bytes written", stats.framebufferWrittenBytes);
    if (stats.audioSamplesSubmitted[0] != 0U || stats.audioSamplesSubmitted[1] != 0U)
    {
        printMetric(output, "Sound samples queued", stats.audioSamplesSubmitted[0]);
        printMetric(output, "Music samples queued", stats.audioSamplesSubmitted[1]);
    }
    printMetric(output, "Branches", stats.branches);
    printMetric(output, "Branches taken", stats.branchesTaken);

    if (machine.stackDiagnosticsAvailable())
    {
        printSection(output, "Stack");
        printMetric(output, "Reserved bytes", riscv32::DEFAULT_STACK_SIZE);
        printMetric(output, "Guard bytes", riscv32::STACK_GUARD_SIZE);
        printMetric(output, "Tracking", machine.stackTrackingActive() ? "active" : "not started");
        printMetric(output, "High-water bytes", machine.stackHighWaterBytes());
        output << std::fixed << std::setprecision(2);
        printMetric(output, "High-water percent",
                    100.0 * ratio(machine.stackHighWaterBytes(), riscv32::DEFAULT_STACK_SIZE));
        output << std::defaultfloat;
        printMetric(output, "Guard", machine.stackGuardIntact() ? "intact" : "VIOLATED");
    }

    if (stats.keyboardEvents != 0U || stats.keyboardEventsDropped != 0U || stats.mouseEvents != 0U)
    {
        printSection(output, "Input");
        printMetric(output, "Keyboard events", stats.keyboardEvents);
        printMetric(output, "Keyboard events dropped", stats.keyboardEventsDropped);
        printMetric(output, "Mouse events", stats.mouseEvents);
    }

    if (stats.blitterCommands != 0U)
    {
        printSection(output, "Blitter");
        printMetric(output, "Commands", stats.blitterCommands);
        printMetric(output, "Fill commands", stats.blitterFillCommands);
        printMetric(output, "Copy commands", stats.blitterCopyCommands);
        printMetric(output, "Transparent copy commands", stats.blitterTransparentCopyCommands);
        printMetric(output, "Transform copy commands", stats.blitterTransformCopyCommands);
        printMetric(output, "Pixels requested", stats.blitterPixelsRequested);
        printMetric(output, "Pixels written", stats.blitterPixelsWritten);
        printMetric(output, "Pixels skipped", stats.blitterPixelsSkipped);
        printMetric(output, "Bytes read", stats.blitterBytesRead);
        printMetric(output, "Bytes written", stats.blitterBytesWritten);
        printMetric(output, "Busy cycles", stats.blitterCyclesBusy);
        output << std::fixed << std::setprecision(2);
        printMetric(output, "Busy percent", 100.0 * ratio(stats.blitterCyclesBusy, stats.cycles));
        output << std::defaultfloat;
    }

    if (machine.storageSectorCount() != 0U || stats.storageReadCommands != 0U || stats.storageWriteCommands != 0U ||
        stats.storageErrors != 0U)
    {
        printSection(output, "Block storage");
        printMetric(output, "Mounted sectors", machine.storageSectorCount());
        printMetric(output, "Sector size", riscv32::STORAGE_SECTOR_SIZE);
        printMetric(output, "Read commands", stats.storageReadCommands);
        printMetric(output, "DMA read commands", stats.storageDmaReadCommands);
        printMetric(output, "PIO read commands", stats.storagePioReadCommands);
        printMetric(output, "Write commands", stats.storageWriteCommands);
        printMetric(output, "Completed commands", stats.storageCompletedCommands);
        printMetric(output, "Sectors read", stats.storageSectorsRead);
        printMetric(output, "Bytes read", stats.storageBytesRead);
        printMetric(output, "Sectors written", stats.storageSectorsWritten);
        printMetric(output, "Bytes written", stats.storageBytesWritten);
        printMetric(output, "Busy cycles", stats.storageCyclesBusy);
        printMetric(output, "Errors", stats.storageErrors);
        output << std::fixed << std::setprecision(2);
        printMetric(output, "Busy percent", 100.0 * ratio(stats.storageCyclesBusy, stats.cycles));
        output << std::defaultfloat;
    }

    if (stats.framesPresented != 0U)
    {
        constexpr int labelWidth = 18;
        constexpr int valueWidth = 14;
        printSection(output, "Frames");
        printMetric(output, "Presented", stats.framesPresented);
        output << '\n'
               << "  " << std::left << std::setw(labelWidth) << "Metric" << std::right << std::setw(valueWidth)
               << "Total" << std::setw(valueWidth) << "Average" << std::setw(valueWidth) << "Minimum"
               << std::setw(valueWidth) << "P95" << std::setw(valueWidth) << "Maximum" << '\n';
        output << "  " << std::string(labelWidth + valueWidth * 5, '-') << '\n';
        output << "  " << std::left << std::setw(labelWidth) << "Instructions" << std::right << std::setw(valueWidth)
               << frameInstructions.total << std::fixed << std::setprecision(2) << std::setw(valueWidth)
               << frameInstructions.average << std::defaultfloat << std::setw(valueWidth) << frameInstructions.minimum
               << std::setw(valueWidth) << frameInstructions.percentile95 << std::setw(valueWidth)
               << frameInstructions.maximum << '\n';
        output << "  " << std::left << std::setw(labelWidth) << "Cycles" << std::right << std::setw(valueWidth)
               << frameCycles.total << std::fixed << std::setprecision(2) << std::setw(valueWidth)
               << frameCycles.average << std::defaultfloat << std::setw(valueWidth) << frameCycles.minimum
               << std::setw(valueWidth) << frameCycles.percentile95 << std::setw(valueWidth) << frameCycles.maximum
               << '\n';

        output << "\n  Estimated frame rate\n"
               << "  " << std::left << std::setw(12) << "Clock" << std::right << std::setw(10) << "FPS" << '\n'
               << "  " << std::string(22, '-') << '\n'
               << std::fixed << std::setprecision(2);
        for (const uint64_t frequencyMhz : {5U, 10U, 25U, 50U})
        {
            output << "  " << std::left << std::setw(12) << (std::to_string(frequencyMhz) + " MHz") << std::right
                   << std::setw(10)
                   << estimatedFramesPerSecond(frequencyMhz * HERTZ_PER_MHZ, frameCycles, stats.framesPresented)
                   << '\n';
        }
        output << std::defaultfloat;
    }

    printSection(output, "Instruction mix");
    output << "  " << std::left << std::setw(14) << "Instruction" << std::right << std::setw(14) << "Count"
           << std::setw(12) << "Percent" << '\n'
           << "  " << std::string(40, '-') << '\n';

    for (std::size_t i = 0; i < stats.instructionCounts.size(); ++i)
    {
        const uint64_t count = stats.instructionCounts[i];
        if (count == 0U)
        {
            continue;
        }
        const auto kind = static_cast<riscv32::InstructionKind>(i);
        output << "  " << std::left << std::setw(14) << riscv32::instructionKindName(kind) << std::right
               << std::setw(14) << count << std::setw(11) << std::fixed << std::setprecision(2)
               << 100.0 * ratio(count, stats.instructions) << "%\n";
    }
    output << std::defaultfloat;
}

std::string shortenName(const std::string& name, const std::size_t maximumLength)
{
    if (name.size() <= maximumLength)
    {
        return name;
    }
    if (maximumLength <= 3U)
    {
        return name.substr(0U, maximumLength);
    }
    return name.substr(0U, maximumLength - 3U) + "...";
}

void printFunctionProfile(const riscv32::FunctionProfiler& profiler, const std::size_t limit)
{
    constexpr int functionWidth = 50;
    constexpr int addressWidth = 12;
    constexpr int countWidth = 16;
    constexpr int percentWidth = 11;
    const std::vector<riscv32::FunctionProfileEntry> entries = profiler.hottest(limit);

    std::ostream& output = std::cout;
    printSection(output, "Function profile");
    printMetric(output, "ELF function symbols", profiler.symbolCount());
    printMetric(output, "Sampled instructions", profiler.sampledInstructions());
    printMetric(output, "Attributed instructions", profiler.attributedInstructions());
    output << std::fixed << std::setprecision(2);
    printMetric(output, "Attributed percent",
                100.0 * ratio(profiler.attributedInstructions(), profiler.sampledInstructions()));
    output << std::defaultfloat << '\n';
    output << "  " << std::left << std::setw(functionWidth) << "Function" << std::setw(addressWidth) << "Address"
           << std::right << std::setw(countWidth) << "Instructions" << std::setw(percentWidth) << "Percent" << '\n'
           << "  " << std::string(functionWidth + addressWidth + countWidth + percentWidth, '-') << '\n';

    uint64_t listedInstructions = 0U;
    for (const riscv32::FunctionProfileEntry& entry : entries)
    {
        listedInstructions += entry.instructions;
        const std::string name = shortenName(riscv32::functionDisplayName(entry.symbol.name), functionWidth - 1U);
        output << "  " << std::left << std::setw(functionWidth) << name << "0x" << std::right << std::hex
               << std::setfill('0') << std::setw(8) << entry.symbol.address << std::dec << std::setfill(' ')
               << std::setw(countWidth) << entry.instructions << std::fixed << std::setprecision(2)
               << std::setw(percentWidth - 1) << 100.0 * ratio(entry.instructions, profiler.sampledInstructions())
               << "%\n"
               << std::defaultfloat;
    }

    const uint64_t otherInstructions = profiler.attributedInstructions() - listedInstructions;
    if (otherInstructions != 0U)
    {
        output << "  " << std::left << std::setw(functionWidth) << "Other functions" << std::setw(addressWidth) << "-"
               << std::right << std::setw(countWidth) << otherInstructions << std::fixed << std::setprecision(2)
               << std::setw(percentWidth - 1) << 100.0 * ratio(otherInstructions, profiler.sampledInstructions())
               << "%\n"
               << std::defaultfloat;
    }
    if (profiler.unattributedInstructions() != 0U)
    {
        output << "  " << std::left << std::setw(functionWidth) << "Unattributed" << std::setw(addressWidth) << "-"
               << std::right << std::setw(countWidth) << profiler.unattributedInstructions() << std::fixed
               << std::setprecision(2) << std::setw(percentWidth - 1)
               << 100.0 * ratio(profiler.unattributedInstructions(), profiler.sampledInstructions()) << "%\n"
               << std::defaultfloat;
    }
}

bool writeStatisticsJson(const std::string& path, const riscv32::Machine& machine, const Options& options,
                         const riscv32::FunctionProfiler* profiler, const double wallSeconds, const char* stopReason,
                         std::string& error)
{
    std::ofstream output(path, std::ios::out | std::ios::trunc);
    if (!output)
    {
        error = "Cannot open statistics file: " + path;
        return false;
    }

    const riscv32::Statistics& stats = machine.statistics();
    const SampleSummary frameInstructions = summarizeSamples(stats.frameInstructions);
    const SampleSummary frameCycles = summarizeSamples(stats.frameCycles);
    output << std::setprecision(17) << "{\n  \"schema_version\": 9,\n  \"program\": ";
    writeJsonString(output, options.elfPath);
    output << ",\n  \"configuration\": {\n    \"clock_hz\": " << options.clockHz
           << ",\n    \"ram_bytes\": " << options.ramSize << ",\n    \"disk_image\": ";
    if (options.diskImagePath.empty())
    {
        output << "null";
    }
    else
    {
        writeJsonString(output, options.diskImagePath);
    }
    output << ",\n    \"disk_sectors\": " << machine.storageSectorCount()
           << ",\n    \"max_instructions\": " << options.maxInstructions << ",\n    \"max_frames\": ";
    if (options.maxFrames == std::numeric_limits<uint64_t>::max())
    {
        output << "null";
    }
    else
    {
        output << options.maxFrames;
    }
    output << ",\n    \"m_extension\": " << (options.enableM ? "true" : "false")
           << ",\n    \"turbo\": " << (options.turbo ? "true" : "false")
           << ",\n    \"window\": " << (options.showWindow ? "true" : "false")
           << ",\n    \"function_profile\": " << (options.profile ? "true" : "false")
           << ",\n    \"profile_top\": " << options.profileTop
           << ",\n    \"realtime_pacing\": " << (options.clockHz != 0U && !options.turbo ? "true" : "false")
           << "\n  },\n  \"stop\": {\n    \"reason\": ";
    writeJsonString(output, stopReason);
    output << ",\n    \"program_counter\": " << machine.programCounter() << ",\n    \"error\": ";
    writeJsonString(output, machine.error());
    output << "\n  },\n  \"summary\": {\n    \"instructions\": " << stats.instructions
           << ",\n    \"cycles\": " << stats.cycles << ",\n    \"active_cycles\": " << stats.cycles - stats.idleCycles
           << ",\n    \"active_cpi\": " << ratio(stats.cycles - stats.idleCycles, stats.instructions)
           << ",\n    \"cpi\": " << ratio(stats.cycles, stats.instructions) << ",\n    \"virtual_seconds\": ";
    if (options.clockHz == 0U)
    {
        output << "null";
    }
    else
    {
        output << ratio(stats.cycles, options.clockHz);
    }
    output
        << ",\n    \"wall_seconds\": " << wallSeconds << ",\n    \"wall_mips\": "
        << (wallSeconds > 0.0 ? static_cast<double>(stats.instructions) / wallSeconds / 1000000.0 : 0.0)
        << "\n  },\n  \"frames\": {\n    \"presented\": " << stats.framesPresented
        << ",\n    \"instructions\": {\n      \"total\": " << frameInstructions.total
        << ",\n      \"average\": " << frameInstructions.average
        << ",\n      \"minimum\": " << frameInstructions.minimum
        << ",\n      \"p95\": " << frameInstructions.percentile95
        << ",\n      \"maximum\": " << frameInstructions.maximum
        << "\n    },\n    \"cycles\": {\n      \"total\": " << frameCycles.total
        << ",\n      \"average\": " << frameCycles.average << ",\n      \"minimum\": " << frameCycles.minimum
        << ",\n      \"p95\": " << frameCycles.percentile95 << ",\n      \"maximum\": " << frameCycles.maximum
        << "\n    },\n    \"estimated_fps\": {\n      \"5_mhz\": "
        << estimatedFramesPerSecond(5U * HERTZ_PER_MHZ, frameCycles, stats.framesPresented)
        << ",\n      \"10_mhz\": " << estimatedFramesPerSecond(10U * HERTZ_PER_MHZ, frameCycles, stats.framesPresented)
        << ",\n      \"25_mhz\": " << estimatedFramesPerSecond(25U * HERTZ_PER_MHZ, frameCycles, stats.framesPresented)
        << ",\n      \"50_mhz\": " << estimatedFramesPerSecond(50U * HERTZ_PER_MHZ, frameCycles, stats.framesPresented)
        << "\n    }\n  },\n  \"memory\": {\n    \"instruction_fetches\": " << stats.instructionFetches
        << ",\n    \"loads\": " << stats.loads << ",\n    \"stores\": " << stats.stores
        << ",\n    \"mmio_reads\": " << stats.mmioReads << ",\n    \"mmio_writes\": " << stats.mmioWrites
        << ",\n    \"framebuffer_reads\": " << stats.framebufferReads
        << ",\n    \"framebuffer_writes\": " << stats.framebufferWrites
        << ",\n    \"framebuffer_read_bytes\": " << stats.framebufferReadBytes
        << ",\n    \"framebuffer_written_bytes\": " << stats.framebufferWrittenBytes
        << "\n  },\n  \"stack\": {\n    \"diagnostics_available\": "
        << (machine.stackDiagnosticsAvailable() ? "true" : "false")
        << ",\n    \"tracking_active\": " << (machine.stackTrackingActive() ? "true" : "false")
        << ",\n    \"reserved_bytes\": " << riscv32::DEFAULT_STACK_SIZE
        << ",\n    \"guard_bytes\": " << riscv32::STACK_GUARD_SIZE
        << ",\n    \"high_water_bytes\": " << machine.stackHighWaterBytes()
        << ",\n    \"high_water_ratio\": " << ratio(machine.stackHighWaterBytes(), riscv32::DEFAULT_STACK_SIZE)
        << ",\n    \"guard_intact\": " << (machine.stackGuardIntact() ? "true" : "false")
        << "\n  },\n  \"blitter\": {\n    \"commands\": " << stats.blitterCommands
        << ",\n    \"fill_commands\": " << stats.blitterFillCommands
        << ",\n    \"copy_commands\": " << stats.blitterCopyCommands
        << ",\n    \"transparent_copy_commands\": " << stats.blitterTransparentCopyCommands
        << ",\n    \"transform_copy_commands\": " << stats.blitterTransformCopyCommands
        << ",\n    \"pixels_requested\": " << stats.blitterPixelsRequested
        << ",\n    \"pixels_written\": " << stats.blitterPixelsWritten
        << ",\n    \"pixels_skipped\": " << stats.blitterPixelsSkipped
        << ",\n    \"bytes_read\": " << stats.blitterBytesRead
        << ",\n    \"bytes_written\": " << stats.blitterBytesWritten
        << ",\n    \"busy_cycles\": " << stats.blitterCyclesBusy
        << ",\n    \"busy_ratio\": " << ratio(stats.blitterCyclesBusy, stats.cycles)
        << "\n  },\n  \"storage\": {\n    \"mounted_sectors\": " << machine.storageSectorCount()
        << ",\n    \"sector_size\": " << riscv32::STORAGE_SECTOR_SIZE
        << ",\n    \"read_commands\": " << stats.storageReadCommands
        << ",\n    \"dma_read_commands\": " << stats.storageDmaReadCommands
        << ",\n    \"pio_read_commands\": " << stats.storagePioReadCommands
        << ",\n    \"write_commands\": " << stats.storageWriteCommands
        << ",\n    \"completed_commands\": " << stats.storageCompletedCommands
        << ",\n    \"sectors_read\": " << stats.storageSectorsRead
        << ",\n    \"bytes_read\": " << stats.storageBytesRead
        << ",\n    \"sectors_written\": " << stats.storageSectorsWritten
        << ",\n    \"bytes_written\": " << stats.storageBytesWritten
        << ",\n    \"busy_cycles\": " << stats.storageCyclesBusy << ",\n    \"errors\": " << stats.storageErrors
        << ",\n    \"busy_ratio\": " << ratio(stats.storageCyclesBusy, stats.cycles)
        << "\n  },\n  \"interrupts\": {\n    \"machine_timer\": " << stats.machineTimerInterrupts
        << ",\n    \"machine_external\": " << stats.machineExternalInterrupts
        << ",\n    \"wfi_idle_cycles\": " << stats.idleCycles
        << ",\n    \"idle_ratio\": " << ratio(stats.idleCycles, stats.cycles)
        << "\n  },\n  \"input\": {\n    \"keyboard_events\": " << stats.keyboardEvents
        << ",\n    \"keyboard_events_dropped\": " << stats.keyboardEventsDropped
        << ",\n    \"mouse_events\": " << stats.mouseEvents
        << "\n  },\n  \"branches\": {\n    \"total\": " << stats.branches << ",\n    \"taken\": " << stats.branchesTaken
        << ",\n    \"not_taken\": " << stats.branches - stats.branchesTaken
        << ",\n    \"taken_ratio\": " << ratio(stats.branchesTaken, stats.branches)
        << "\n  },\n  \"instruction_counts\": {\n";

    for (std::size_t i = 0; i < stats.instructionCounts.size(); ++i)
    {
        const auto kind = static_cast<riscv32::InstructionKind>(i);
        output << "    \"" << riscv32::instructionKindName(kind) << "\": " << stats.instructionCounts[i]
               << (i + 1U == stats.instructionCounts.size() ? "\n" : ",\n");
    }
    output << "  },\n  \"function_profile\": ";
    if (profiler == nullptr)
    {
        output << "null\n";
    }
    else
    {
        const std::vector<riscv32::FunctionProfileEntry> entries = profiler->hottest(options.profileTop);
        uint64_t listedInstructions = 0U;
        output << "{\n    \"symbol_count\": " << profiler->symbolCount()
               << ",\n    \"sampled_instructions\": " << profiler->sampledInstructions()
               << ",\n    \"attributed_instructions\": " << profiler->attributedInstructions()
               << ",\n    \"unattributed_instructions\": " << profiler->unattributedInstructions()
               << ",\n    \"functions\": [";
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            const riscv32::FunctionProfileEntry& entry = entries[i];
            listedInstructions += entry.instructions;
            output << (i == 0U ? "\n" : ",\n") << "      {\"name\": ";
            writeJsonString(output, riscv32::functionDisplayName(entry.symbol.name));
            output << ", \"symbol\": ";
            writeJsonString(output, entry.symbol.name);
            output << ", \"address\": " << entry.symbol.address << ", \"size\": " << entry.symbol.size
                   << ", \"instructions\": " << entry.instructions
                   << ", \"ratio\": " << ratio(entry.instructions, profiler->sampledInstructions()) << '}';
        }
        if (!entries.empty())
        {
            output << '\n';
        }
        output << "    ],\n    \"other_function_instructions\": "
               << profiler->attributedInstructions() - listedInstructions << "\n  }\n";
    }
    output << "}\n";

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

    std::vector<ReplayEvent> replayEvents;
    if (!options.inputReplayPath.empty() && !readInputReplay(options.inputReplayPath, replayEvents))
    {
        return 1;
    }

    riscv32::Machine machine(options.ramSize, options.enableM, options.clockHz);
    machine.setUartOutput(
        [](const uint8_t byte)
        {
            std::cout.put(static_cast<char>(byte));
            std::cout.flush();
        });

    if (!options.diskImagePath.empty())
    {
        std::vector<uint8_t> diskImage;
        std::string error;
        if (!readDiskImage(options.diskImagePath, diskImage, error))
        {
            std::cerr << error << '\n';
            return 2;
        }
        machine.mountStorageImage(std::move(diskImage));
    }

    riscv32::ElfLoadResult loadResult = riscv32::loadElfFile(options.elfPath, machine);
    if (!loadResult.success)
    {
        std::cerr << "ELF load failed: " << loadResult.error << '\n';
        return 2;
    }

    std::optional<riscv32::FunctionProfiler> functionProfiler;
    if (options.profile)
    {
        functionProfiler.emplace(std::move(loadResult.functionSymbols));
        if (functionProfiler->symbolCount() == 0U)
        {
            std::cerr << "Function profiling requested, but the ELF file has no sized function symbols\n";
            return 2;
        }
    }

    riscv32::AudioOutput audioOutput;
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
        machine.setAudioOutput(
            [&audioOutput](uint32_t voice, const uint8_t* samples, uint32_t length, uint32_t rate, uint32_t volume, bool loop)
            {
                audioOutput.play(voice, samples, length, rate, volume, loop);
            });
    }

    const uint64_t pacingClockHz = options.turbo ? 0U : options.clockHz;
    const ClockResolutionGuard clockResolution(pacingClockHz != 0U);
    const auto start = std::chrono::steady_clock::now();
    uint64_t executed = 0;
    uint64_t displayedFrames = machine.statistics().framesPresented;
    uint64_t lastWindowUpdateCycle = machine.statistics().cycles;
    uint64_t lastPacingCycle = machine.statistics().cycles;
    std::size_t nextReplayEvent = 0;
    while (!stoppedByWindow && executed < options.maxInstructions &&
           machine.statistics().framesPresented < options.maxFrames)
    {
        while (nextReplayEvent < replayEvents.size() &&
               replayEvents[nextReplayEvent].cycle <= machine.statistics().cycles)
        {
            replayEvents[nextReplayEvent++].deliver(machine);
        }

        const uint64_t instructionsBeforeStep = machine.statistics().instructions;
        const bool keepRunning = machine.step();
        if (functionProfiler.has_value() && machine.statistics().instructions != instructionsBeforeStep)
        {
            functionProfiler->record(machine.lastInstructionAddress());
        }
        if (!keepRunning)
        {
            break;
        }
        ++executed;
        const uint64_t currentCycle = machine.statistics().cycles;
        const bool framePresented = machine.statistics().framesPresented != displayedFrames;
        if (windowOpen && (framePresented || currentCycle - lastWindowUpdateCycle >= PACING_BATCH_CYCLES) &&
            !displayWindow.update(machine, framePresented))
        {
            windowOpen = false;
            stoppedByWindow = true;
            break;
        }
        if (framePresented)
        {
            displayedFrames = machine.statistics().framesPresented;
        }
        if (windowOpen && (framePresented || currentCycle - lastWindowUpdateCycle >= PACING_BATCH_CYCLES))
        {
            lastWindowUpdateCycle = currentCycle;
        }
        if (pacingClockHz != 0U && currentCycle - lastPacingCycle >= PACING_BATCH_CYCLES)
        {
            waitForVirtualTime(start, currentCycle, pacingClockHz);
            lastPacingCycle = currentCycle;
        }
    }

    for (uint32_t voice = 0; voice < riscv32::AUDIO_VOICE_COUNT; ++voice)
    {
        audioOutput.play(voice, nullptr, 0, 0, 0, false);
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
    const bool stoppedByFrameLimit = !stoppedByWindow && machine.stopReason() == riscv32::StopReason::none &&
                                     machine.statistics().framesPresented >= options.maxFrames;
    const char* effectiveStopReason = stoppedByWindow       ? "window closed"
                                      : stoppedByFrameLimit ? "frame limit"
                                                            : stopReasonName(machine.stopReason());
    if (options.printStats)
    {
        printStatistics(machine, options, elapsed, effectiveStopReason);
    }
    if (functionProfiler.has_value())
    {
        printFunctionProfile(*functionProfiler, options.profileTop);
    }

    if (!options.statsJsonPath.empty())
    {
        std::string error;
        if (!writeStatisticsJson(options.statsJsonPath, machine, options,
                                 functionProfiler.has_value() ? &*functionProfiler : nullptr, elapsed,
                                 effectiveStopReason, error))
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

    if (options.diskWriteback && machine.storageDirty())
    {
        std::string error;
        if (!writeDiskImage(options.diskImagePath, machine.storageImage(), error))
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
    else if (machine.stopReason() == riscv32::StopReason::none && !stoppedByFrameLimit)
    {
        std::cerr << "Instruction limit reached\n";
        exitCode = 3;
    }

    if (windowOpen && !options.closeWindowOnExit)
    {
        displayWindow.showStopped();
        while (displayWindow.update(machine, true))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
    return exitCode;
}
