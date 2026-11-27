#include "riscv32/machine.h"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

namespace
{
constexpr uint32_t CSR_MSTATUS = 0x300U;
constexpr uint32_t CSR_MIE = 0x304U;
constexpr uint32_t CSR_MTVEC = 0x305U;
constexpr uint32_t CSR_MSCRATCH = 0x340U;
constexpr uint32_t CSR_MEPC = 0x341U;
constexpr uint32_t CSR_MCAUSE = 0x342U;
constexpr uint32_t CSR_MTVAL = 0x343U;
constexpr uint32_t CSR_MIP = 0x344U;
constexpr uint32_t MSTATUS_MIE = 1U << 3U;
constexpr uint32_t MSTATUS_MPIE = 1U << 7U;
constexpr uint32_t MSTATUS_MPP_MASK = 3U << 11U;
constexpr uint32_t MSTATUS_MPP_MACHINE = 3U << 11U;
constexpr uint32_t MIE_MTIE = 1U << 7U;
constexpr uint32_t MIE_MEIE = 1U << 11U;
constexpr uint32_t MIP_MTIP = 1U << 7U;
constexpr uint32_t MIP_MEIP = 1U << 11U;
constexpr uint32_t MACHINE_TIMER_INTERRUPT_CAUSE = 0x80000007U;
constexpr uint32_t MACHINE_EXTERNAL_INTERRUPT_CAUSE = 0x8000000bU;

int32_t signExtend(const uint32_t value, const unsigned bitCount)
{
    const uint32_t signBit = uint32_t{1} << (bitCount - 1U);
    return static_cast<int32_t>((value ^ signBit) - signBit);
}

std::string hexValue(const uint32_t value)
{
    std::ostringstream stream;
    stream << "0x" << std::hex << std::setw(8) << std::setfill('0') << value;
    return stream.str();
}
} // namespace

namespace riscv32
{
const char* instructionKindName(const InstructionKind kind)
{
    static constexpr std::array<const char*, INSTRUCTION_KIND_COUNT> names = {
        "LUI",  "AUIPC", "JAL",    "JALR",   "BEQ",   "BNE",   "BLT",   "BGE",    "BLTU",    "BGEU",   "LB",   "LH",
        "LW",   "LBU",   "LHU",    "SB",     "SH",    "SW",    "ADDI",  "SLTI",   "SLTIU",   "XORI",   "ORI",  "ANDI",
        "SLLI", "SRLI",  "SRAI",   "ADD",    "SUB",   "SLL",   "SLT",   "SLTU",   "XOR",     "SRL",    "SRA",  "OR",
        "AND",  "FENCE", "ECALL",  "EBREAK", "CSRRW", "CSRRS", "CSRRC", "CSRRWI", "CSRRSI",  "CSRRCI", "MRET", "WFI",
        "MUL",  "MULH",  "MULHSU", "MULHU",  "DIV",   "DIVU",  "REM",   "REMU",   "ILLEGAL",
    };

    const std::size_t index = static_cast<std::size_t>(kind);
    return index < names.size() ? names[index] : "ILLEGAL";
}

Machine::Machine(const std::size_t ramSize, const bool enableMExtension, const uint64_t clockHz)
    : _ram(ramSize), _framebuffer(FRAMEBUFFER_SIZE), _enableMExtension(enableMExtension), _clockHz(clockHz)
{
}

void Machine::reset(const uint32_t entryPoint)
{
    _registers.fill(0);
    _pc = entryPoint;
    _lastInstructionAddress = entryPoint;
    _statistics = {};
    _keyboardQueueHead = 0;
    _keyboardQueueSize = 0;
    _keyboardQueueOverflow = false;
    _mouseQueueHead = 0;
    _mouseQueueSize = 0;
    _mouseX = 0;
    _mouseY = 0;
    _mouseButtons = 0;
    _mouseWheel = 0;
    _mouseSequence = 0;
    _timerCompare = std::numeric_limits<uint64_t>::max();
    _mstatus = 0U;
    _mie = 0U;
    _mtvec = 0U;
    _mscratch = 0U;
    _mepc = 0U;
    _mcause = 0U;
    _mtval = 0U;
    _lastFrameInstruction = 0;
    _lastFrameCycle = 0;
    _framePresentationPending = false;
    _blitterSource = 0;
    _blitterDestination = 0;
    _blitterSourceStride = 0;
    _blitterDestinationStride = 0;
    _blitterWidth = 0;
    _blitterHeight = 0;
    _blitterColor = 0;
    _blitterTransparentColor = 0;
    _blitterTransformSource = 0;
    _blitterTransformStride = 0;
    _blitterActiveCommand = 0;
    _blitterX = 0;
    _blitterY = 0;
    _blitterSourceLatch = 0;
    _blitterPhase = 0;
    _blitterBusy = false;
    _storageSector = 0;
    _storageDestination = 0;
    _storageCount = 0;
    _storageActiveCommand = 0;
    _storageError = STORAGE_ERROR_NONE;
    _storageTransferOffset = 0;
    _storageBusy = false;
    _storageInterruptEnabled = false;
    _storageInterruptPending = false;
    _storagePioData = 0U;
    _storagePioDataReady = false;
    _storageDirty = false;
    _audioSource = 0;
    _audioLength = 0;
    _audioRate = 0;
    _audioVoice = 0;
    _audioVolume = 100;
    _audioEndUs.fill(0);
    if (_audioOutput)
    {
        for (uint32_t voice = 0; voice < AUDIO_VOICE_COUNT; ++voice)
        {
            _audioOutput(voice, nullptr, 0, 0, 0, false);
        }
    }
    initializeStackDiagnostics();
    _stopReason = StopReason::none;
    _error.clear();
}

bool Machine::loadImage(const uint32_t address, const uint8_t* data, const std::size_t size)
{
    if (size == 0)
    {
        return true;
    }
    if (data == nullptr)
    {
        return fail("Cannot load an image from a null pointer");
    }

    const uint64_t end = static_cast<uint64_t>(address) + size;
    if (address >= ROM_BASE && end <= static_cast<uint64_t>(ROM_BASE) + ROM_SIZE)
    {
        std::copy_n(data, size, _rom.begin() + (address - ROM_BASE));
        return true;
    }
    if (address >= RAM_BASE && end <= static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        std::copy_n(data, size, _ram.begin() + (address - RAM_BASE));
        return true;
    }

    return fail("Image range is outside ROM and RAM at " + hexValue(address));
}

bool Machine::loadImage(const uint32_t address, const std::vector<uint8_t>& data)
{
    return loadImage(address, data.data(), data.size());
}

bool Machine::zeroImage(const uint32_t address, const std::size_t size)
{
    if (size == 0)
    {
        return true;
    }

    const uint64_t end = static_cast<uint64_t>(address) + size;
    if (address >= ROM_BASE && end <= static_cast<uint64_t>(ROM_BASE) + ROM_SIZE)
    {
        std::fill_n(_rom.begin() + (address - ROM_BASE), size, uint8_t{0});
        return true;
    }
    if (address >= RAM_BASE && end <= static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        std::fill_n(_ram.begin() + (address - RAM_BASE), size, uint8_t{0});
        return true;
    }

    return fail("Zero-fill range is outside ROM and RAM at " + hexValue(address));
}

void Machine::mountStorageImage(std::vector<uint8_t> image)
{
    const std::size_t remainder = image.size() % STORAGE_SECTOR_SIZE;
    if (remainder != 0U)
    {
        image.resize(image.size() + STORAGE_SECTOR_SIZE - remainder, 0U);
    }
    _storageImage = std::move(image);
    _storageSector = 0U;
    _storageDestination = 0U;
    _storageCount = 0U;
    _storageActiveCommand = 0U;
    _storageError = STORAGE_ERROR_NONE;
    _storageTransferOffset = 0U;
    _storageBusy = false;
    _storageInterruptEnabled = false;
    _storageInterruptPending = false;
    _storagePioData = 0U;
    _storagePioDataReady = false;
    _storageDirty = false;
}

void Machine::setUartOutput(std::function<void(uint8_t)> output)
{
    _uartOutput = std::move(output);
}

void Machine::pushKeyEvent(const uint16_t code, const bool pressed, const bool repeated)
{
    ++_statistics.keyboardEvents;
    if (_keyboardQueueSize == _keyboardQueue.size())
    {
        _keyboardQueueOverflow = true;
        ++_statistics.keyboardEventsDropped;
        return;
    }

    uint32_t event = code;
    if (pressed)
    {
        event |= KEY_EVENT_PRESSED;
    }
    if (repeated)
    {
        event |= KEY_EVENT_REPEAT;
    }
    const std::size_t tail = (_keyboardQueueHead + _keyboardQueueSize) % _keyboardQueue.size();
    _keyboardQueue[tail] = event;
    ++_keyboardQueueSize;
}

void Machine::setMouseState(const uint32_t x, const uint32_t y, const uint32_t buttons)
{
    if (_mouseX == x && _mouseY == y && _mouseButtons == buttons)
    {
        return;
    }
    const bool buttonTransition = buttons != _mouseButtons;
    _mouseX = x;
    _mouseY = y;
    _mouseButtons = buttons;
    ++_mouseSequence;
    ++_statistics.mouseEvents;
    enqueueMouseEvent(!buttonTransition);
}

void Machine::addMouseWheel(const int32_t steps)
{
    if (steps == 0)
    {
        return;
    }
    _mouseWheel += static_cast<uint32_t>(steps);
    ++_mouseSequence;
    ++_statistics.mouseEvents;
    enqueueMouseEvent(true);
}

void Machine::enqueueMouseEvent(const bool coalescible)
{
    const MouseEvent event{_mouseX, _mouseY, _mouseButtons, _mouseSequence, coalescible};

    if (coalescible && _mouseQueueSize != 0U)
    {
        const std::size_t tail = (_mouseQueueHead + _mouseQueueSize - 1U) % _mouseQueue.size();
        if (_mouseQueue[tail].coalescible && _mouseQueue[tail].buttons == event.buttons)
        {
            _mouseQueue[tail] = event;
            return;
        }
    }

    if (_mouseQueueSize == _mouseQueue.size())
    {
        return;
    }

    const std::size_t tail = (_mouseQueueHead + _mouseQueueSize) % _mouseQueue.size();
    _mouseQueue[tail] = event;
    ++_mouseQueueSize;
}

uint32_t Machine::programCounter() const
{
    return _pc;
}

uint32_t Machine::lastInstructionAddress() const
{
    return _lastInstructionAddress;
}

void Machine::setProgramCounter(const uint32_t value)
{
    _pc = value;
    _stopReason = StopReason::none;
    _error.clear();
}

uint32_t Machine::registerValue(const std::size_t index) const
{
    return index < _registers.size() ? _registers[index] : 0;
}

void Machine::setRegister(const std::size_t index, const uint32_t value)
{
    if (index > 0 && index < _registers.size())
    {
        _registers[index] = value;
    }
}

uint32_t Machine::debugRead32(const uint32_t address) const
{
    uint32_t value = 0;
    return readMapped(address, 4, value) ? value : 0;
}

const Statistics& Machine::statistics() const
{
    return _statistics;
}

const std::vector<uint8_t>& Machine::framebuffer() const
{
    return _framebuffer;
}

uint32_t Machine::paletteColor(const std::size_t index) const
{
    if (index >= PALETTE_ENTRY_COUNT)
    {
        return 0U;
    }

    const std::size_t offset = index * sizeof(uint32_t);
    uint32_t color = 0;
    for (unsigned i = 0; i < sizeof(uint32_t); ++i)
    {
        color |= static_cast<uint32_t>(_palette[offset + i]) << (i * 8U);
    }
    return color;
}

uint64_t Machine::storageSectorCount() const
{
    return _storageImage.size() / STORAGE_SECTOR_SIZE;
}

const std::vector<uint8_t>& Machine::storageImage() const
{
    return _storageImage;
}

bool Machine::storageDirty() const
{
    return _storageDirty;
}

bool Machine::stackDiagnosticsAvailable() const
{
    return _stackDiagnosticsAvailable;
}

bool Machine::stackTrackingActive() const
{
    return _stackTrackingActive;
}

uint64_t Machine::stackHighWaterBytes() const
{
    if (!_stackDiagnosticsAvailable || !_stackTrackingActive)
    {
        return 0U;
    }

    uint64_t touchedBytes = 0U;
    const std::size_t stackOffset = DEFAULT_STACK_BOTTOM - RAM_BASE;
    for (std::size_t i = 0U; i < DEFAULT_STACK_SIZE; ++i)
    {
        if (_ram[stackOffset + i] != STACK_FILL_BYTE)
        {
            touchedBytes = DEFAULT_STACK_SIZE - i;
            break;
        }
    }
    const uint64_t allocatedBytes = DEFAULT_STACK_TOP - _minimumStackPointer;
    return std::max(touchedBytes, allocatedBytes);
}

bool Machine::stackGuardIntact() const
{
    if (!_stackDiagnosticsAvailable || _stackGuardViolated)
    {
        return false;
    }

    const std::size_t guardOffset = STACK_GUARD_BASE - RAM_BASE;
    return std::all_of(_ram.begin() + guardOffset, _ram.begin() + guardOffset + STACK_GUARD_SIZE,
                       [](const uint8_t byte) { return byte == STACK_GUARD_BYTE; });
}

StopReason Machine::stopReason() const
{
    return _stopReason;
}

const std::string& Machine::error() const
{
    return _error;
}

bool Machine::mExtensionEnabled() const
{
    return _enableMExtension;
}

void Machine::initializeStackDiagnostics()
{
    _stackDiagnosticsAvailable = _ram.size() >= DEFAULT_RAM_SIZE;
    _stackTrackingActive = false;
    _stackGuardViolated = false;
    _minimumStackPointer = DEFAULT_STACK_TOP;
    if (!_stackDiagnosticsAvailable)
    {
        return;
    }

    const std::size_t guardOffset = STACK_GUARD_BASE - RAM_BASE;
    const std::size_t stackOffset = DEFAULT_STACK_BOTTOM - RAM_BASE;
    std::fill_n(_ram.begin() + guardOffset, STACK_GUARD_SIZE, STACK_GUARD_BYTE);
    std::fill_n(_ram.begin() + stackOffset, DEFAULT_STACK_SIZE, STACK_FILL_BYTE);
}

bool Machine::observeStackPointer()
{
    if (!_stackDiagnosticsAvailable)
    {
        return true;
    }

    const uint32_t stackPointer = _registers[2];
    if (!_stackTrackingActive)
    {
        if (stackPointer != DEFAULT_STACK_TOP)
        {
            return true;
        }
        _stackTrackingActive = true;
    }

    if (stackPointer < DEFAULT_STACK_BOTTOM || stackPointer > DEFAULT_STACK_TOP)
    {
        _stackGuardViolated = true;
        return fail("Stack pointer left the reserved 1 MiB region: " + hexValue(stackPointer));
    }
    _minimumStackPointer = std::min(_minimumStackPointer, stackPointer);
    return true;
}

bool Machine::readCsr(const uint32_t address, uint32_t& value)
{
    switch (address)
    {
    case CSR_MSTATUS:
        value = _mstatus;
        return true;
    case CSR_MIE:
        value = _mie;
        return true;
    case CSR_MTVEC:
        value = _mtvec;
        return true;
    case CSR_MSCRATCH:
        value = _mscratch;
        return true;
    case CSR_MEPC:
        value = _mepc;
        return true;
    case CSR_MCAUSE:
        value = _mcause;
        return true;
    case CSR_MTVAL:
        value = _mtval;
        return true;
    case CSR_MIP:
        value = 0U;
        if (timerInterruptPending())
        {
            value |= MIP_MTIP;
        }
        if (storageExternalInterruptPending())
        {
            value |= MIP_MEIP;
        }
        return true;
    default:
        return fail("Unsupported CSR " + hexValue(address));
    }
}

bool Machine::writeCsr(const uint32_t address, const uint32_t value)
{
    switch (address)
    {
    case CSR_MSTATUS:
        _mstatus = value & (MSTATUS_MIE | MSTATUS_MPIE | MSTATUS_MPP_MASK);
        return true;
    case CSR_MIE:
        _mie = value & (MIE_MTIE | MIE_MEIE);
        return true;
    case CSR_MTVEC:
        if ((value & 3U) != 0U)
        {
            return fail("Only direct-mode mtvec is supported");
        }
        _mtvec = value;
        return true;
    case CSR_MSCRATCH:
        _mscratch = value;
        return true;
    case CSR_MEPC:
        _mepc = value & ~uint32_t{3};
        return true;
    case CSR_MCAUSE:
        _mcause = value;
        return true;
    case CSR_MTVAL:
        _mtval = value;
        return true;
    case CSR_MIP:
        return fail("CSR mip is read-only in this machine");
    default:
        return fail("Unsupported CSR " + hexValue(address));
    }
}

bool Machine::timerInterruptPending() const
{
    return _timerCompare != std::numeric_limits<uint64_t>::max() && _statistics.cycles >= _timerCompare;
}

bool Machine::storageExternalInterruptPending() const
{
    return _storageInterruptEnabled && _storageInterruptPending;
}

void Machine::enterMachineInterrupt(const uint32_t cause)
{
    if ((_mstatus & MSTATUS_MIE) != 0U)
    {
        _mstatus |= MSTATUS_MPIE;
    }
    else
    {
        _mstatus &= ~MSTATUS_MPIE;
    }
    _mstatus = (_mstatus & ~(MSTATUS_MIE | MSTATUS_MPP_MASK)) | MSTATUS_MPP_MACHINE;
    _mepc = _pc;
    _mcause = cause;
    _mtval = 0U;
    _pc = _mtvec;
}

void Machine::advanceIdleCycles(uint64_t cycles)
{
    while (cycles != 0U && (_blitterBusy || _storageBusy))
    {
        ++_statistics.cycles;
        ++_statistics.idleCycles;
        tickDevices();
        --cycles;
    }
    _statistics.cycles += cycles;
    _statistics.idleCycles += cycles;
}

void Machine::tickDevices()
{
    tickBlitter();
    tickStorage();
}

bool Machine::validBlitterRectangle(const uint32_t address, const uint32_t stride, const uint32_t width,
                                    const uint32_t height, const bool writable) const
{
    if (width == 0U || height == 0U || stride < width)
    {
        return false;
    }

    const uint64_t rowOffset = static_cast<uint64_t>(height - 1U) * stride;
    if (rowOffset > std::numeric_limits<uint64_t>::max() - address)
    {
        return false;
    }
    const uint64_t finalRow = static_cast<uint64_t>(address) + rowOffset;
    if (width > std::numeric_limits<uint64_t>::max() - finalRow)
    {
        return false;
    }
    const uint64_t end = finalRow + width;

    const auto within = [address, end](const uint32_t base, const uint64_t size)
    { return address >= base && end <= static_cast<uint64_t>(base) + size; };
    if (within(RAM_BASE, _ram.size()) || within(FRAMEBUFFER_BASE, FRAMEBUFFER_SIZE))
    {
        return true;
    }
    return !writable && within(ROM_BASE, ROM_SIZE);
}

uint8_t Machine::readBlitterByte(const uint32_t address)
{
    if (address >= ROM_BASE && address < ROM_BASE + ROM_SIZE)
    {
        return _rom[address - ROM_BASE];
    }
    if (address >= RAM_BASE && static_cast<uint64_t>(address) < static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        return _ram[address - RAM_BASE];
    }

    ++_statistics.framebufferReads;
    ++_statistics.framebufferReadBytes;
    return _framebuffer[address - FRAMEBUFFER_BASE];
}

void Machine::writeBlitterByte(const uint32_t address, const uint8_t value)
{
    if (address >= RAM_BASE && static_cast<uint64_t>(address) < static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        _ram[address - RAM_BASE] = value;
        return;
    }

    ++_statistics.framebufferWrites;
    ++_statistics.framebufferWrittenBytes;
    _framebuffer[address - FRAMEBUFFER_BASE] = value;
}

bool Machine::startBlitter(const uint32_t command)
{
    if (_blitterBusy)
    {
        return fail("Blitter command issued while busy");
    }
    if (command != BLITTER_COMMAND_FILL && command != BLITTER_COMMAND_COPY &&
        command != BLITTER_COMMAND_COPY_TRANSPARENT && command != BLITTER_COMMAND_COPY_TRANSFORM)
    {
        return fail("Unknown blitter command " + hexValue(command));
    }
    if (!validBlitterRectangle(_blitterDestination, _blitterDestinationStride, _blitterWidth, _blitterHeight, true))
    {
        return fail("Invalid blitter destination rectangle");
    }
    if (command != BLITTER_COMMAND_FILL &&
        !validBlitterRectangle(_blitterSource, _blitterSourceStride, _blitterWidth, _blitterHeight, false))
    {
        return fail("Invalid blitter source rectangle");
    }
    if (command == BLITTER_COMMAND_COPY_TRANSFORM &&
        !validBlitterRectangle(_blitterTransformSource, _blitterTransformStride, _blitterWidth, _blitterHeight, false))
    {
        return fail("Invalid blitter transform rectangle");
    }

    _blitterActiveCommand = command;
    _blitterX = 0U;
    _blitterY = 0U;
    _blitterSourceLatch = 0U;
    _blitterPhase = 0U;
    _blitterBusy = true;
    ++_statistics.blitterCommands;
    _statistics.blitterPixelsRequested += static_cast<uint64_t>(_blitterWidth) * _blitterHeight;
    if (command == BLITTER_COMMAND_FILL)
    {
        ++_statistics.blitterFillCommands;
    }
    else if (command == BLITTER_COMMAND_COPY)
    {
        ++_statistics.blitterCopyCommands;
    }
    else if (command == BLITTER_COMMAND_COPY_TRANSPARENT)
    {
        ++_statistics.blitterTransparentCopyCommands;
    }
    else
    {
        ++_statistics.blitterTransformCopyCommands;
    }
    return true;
}

void Machine::advanceBlitterPixel()
{
    ++_blitterX;
    if (_blitterX < _blitterWidth)
    {
        return;
    }

    _blitterX = 0U;
    ++_blitterY;
    if (_blitterY == _blitterHeight)
    {
        _blitterBusy = false;
        _blitterActiveCommand = 0U;
        _blitterPhase = 0U;
    }
}

void Machine::tickBlitter()
{
    if (!_blitterBusy)
    {
        return;
    }

    ++_statistics.blitterCyclesBusy;
    const uint32_t destination =
        static_cast<uint32_t>(static_cast<uint64_t>(_blitterDestination) +
                              static_cast<uint64_t>(_blitterY) * _blitterDestinationStride + _blitterX);
    if (_blitterActiveCommand == BLITTER_COMMAND_FILL)
    {
        writeBlitterByte(destination, _blitterColor);
        ++_statistics.blitterPixelsWritten;
        ++_statistics.blitterBytesWritten;
        advanceBlitterPixel();
        return;
    }

    if (_blitterActiveCommand == BLITTER_COMMAND_COPY_TRANSFORM && _blitterPhase == 0U)
    {
        const uint32_t transform =
            static_cast<uint32_t>(static_cast<uint64_t>(_blitterTransformSource) +
                                  static_cast<uint64_t>(_blitterY) * _blitterTransformStride + _blitterX);
        const uint8_t transformValue = readBlitterByte(transform);
        ++_statistics.blitterBytesRead;
        if (transformValue == 1U)
        {
            ++_statistics.blitterPixelsSkipped;
            advanceBlitterPixel();
            return;
        }
        if (transformValue != 0U)
        {
            _blitterBusy = false;
            _blitterActiveCommand = 0U;
            _blitterPhase = 0U;
            fail("Unsupported blitter transform value " + hexValue(transformValue));
            return;
        }
        _blitterPhase = 1U;
        return;
    }

    if (_blitterPhase == 0U || (_blitterActiveCommand == BLITTER_COMMAND_COPY_TRANSFORM && _blitterPhase == 1U))
    {
        const uint32_t source =
            static_cast<uint32_t>(static_cast<uint64_t>(_blitterSource) +
                                  static_cast<uint64_t>(_blitterY) * _blitterSourceStride + _blitterX);
        _blitterSourceLatch = readBlitterByte(source);
        ++_statistics.blitterBytesRead;
        ++_blitterPhase;
        return;
    }

    if (_blitterActiveCommand == BLITTER_COMMAND_COPY_TRANSPARENT && _blitterSourceLatch == _blitterTransparentColor)
    {
        ++_statistics.blitterPixelsSkipped;
    }
    else
    {
        writeBlitterByte(destination, _blitterSourceLatch);
        ++_statistics.blitterPixelsWritten;
        ++_statistics.blitterBytesWritten;
    }
    _blitterPhase = 0U;
    advanceBlitterPixel();
}

void Machine::setStorageError(const uint32_t error)
{
    _storageError = error;
    ++_statistics.storageErrors;
}

bool Machine::startStorage(const uint32_t command)
{
    if (_storageBusy)
    {
        setStorageError(STORAGE_ERROR_BUSY);
        return true;
    }

    _storageError = STORAGE_ERROR_NONE;
    _storageInterruptPending = false;
    if (command != STORAGE_COMMAND_READ && command != STORAGE_COMMAND_READ_PIO && command != STORAGE_COMMAND_WRITE)
    {
        setStorageError(STORAGE_ERROR_INVALID_COMMAND);
        return true;
    }
    if (_storageImage.empty())
    {
        setStorageError(STORAGE_ERROR_NO_MEDIA);
        return true;
    }
    if (_storageCount == 0U || _storageSector >= storageSectorCount() ||
        _storageCount > storageSectorCount() - _storageSector)
    {
        setStorageError(STORAGE_ERROR_OUT_OF_RANGE);
        return true;
    }

    const uint64_t byteCount = static_cast<uint64_t>(_storageCount) * STORAGE_SECTOR_SIZE;
    const uint64_t destinationEnd = static_cast<uint64_t>(_storageDestination) + byteCount;
    if ((command == STORAGE_COMMAND_READ || command == STORAGE_COMMAND_WRITE) &&
        (_storageDestination < RAM_BASE || destinationEnd > static_cast<uint64_t>(RAM_BASE) + _ram.size()))
    {
        setStorageError(STORAGE_ERROR_INVALID_BUFFER);
        return true;
    }

    _storageActiveCommand = command;
    _storageTransferOffset = 0U;
    _storageBusy = true;
    _storagePioDataReady = false;
    if (command == STORAGE_COMMAND_READ)
    {
        ++_statistics.storageReadCommands;
        ++_statistics.storageDmaReadCommands;
    }
    else if (command == STORAGE_COMMAND_READ_PIO)
    {
        ++_statistics.storageReadCommands;
        ++_statistics.storagePioReadCommands;
    }
    else
    {
        ++_statistics.storageWriteCommands;
    }
    return true;
}

void Machine::tickStorage()
{
    if (!_storageBusy)
    {
        return;
    }

    ++_statistics.storageCyclesBusy;
    const uint64_t byteCount = static_cast<uint64_t>(_storageCount) * STORAGE_SECTOR_SIZE;
    if (_storageActiveCommand == STORAGE_COMMAND_READ_PIO)
    {
        if (_storagePioDataReady)
        {
            return;
        }
        if (_storageTransferOffset == byteCount)
        {
            completeStorage();
            return;
        }

        const uint64_t sourceOffset = _storageSector * STORAGE_SECTOR_SIZE + _storageTransferOffset;
        _storagePioData = _storageImage[static_cast<std::size_t>(sourceOffset)];
        _storagePioDataReady = true;
        ++_statistics.storageBytesRead;
        if ((_storageTransferOffset + 1U) % STORAGE_SECTOR_SIZE == 0U)
        {
            ++_statistics.storageSectorsRead;
        }
        return;
    }

    const uint64_t storageOffset = _storageSector * STORAGE_SECTOR_SIZE + _storageTransferOffset;
    const uint64_t ramOffset = static_cast<uint64_t>(_storageDestination - RAM_BASE) + _storageTransferOffset;
    if (_storageActiveCommand == STORAGE_COMMAND_WRITE)
    {
        _storageImage[static_cast<std::size_t>(storageOffset)] = _ram[static_cast<std::size_t>(ramOffset)];
        _storageDirty = true;
        ++_statistics.storageBytesWritten;
    }
    else
    {
        _ram[static_cast<std::size_t>(ramOffset)] = _storageImage[static_cast<std::size_t>(storageOffset)];
        ++_statistics.storageBytesRead;
    }
    ++_storageTransferOffset;
    if (_storageTransferOffset % STORAGE_SECTOR_SIZE == 0U)
    {
        if (_storageActiveCommand == STORAGE_COMMAND_WRITE)
        {
            ++_statistics.storageSectorsWritten;
        }
        else
        {
            ++_statistics.storageSectorsRead;
        }
    }

    if (_storageTransferOffset == byteCount)
    {
        completeStorage();
    }
}

void Machine::completeStorage()
{
    _storageBusy = false;
    _storageActiveCommand = 0U;
    _storagePioDataReady = false;
    _storageInterruptPending = true;
    ++_statistics.storageCompletedCommands;
}

void Machine::setAudioOutput(AudioOutput output)
{
    _audioOutput = std::move(output);
}

uint64_t Machine::audioTimeMicroseconds() const
{
    return _clockHz == 0U ? _statistics.cycles / 10U : virtualMicroseconds();
}

bool Machine::writeAudio(const uint32_t address, const uint32_t value)
{
    switch (address)
    {
    case AUDIO_SOURCE:
        _audioSource = value;
        return true;
    case AUDIO_LENGTH:
        _audioLength = value;
        return true;
    case AUDIO_RATE:
        _audioRate = value;
        return true;
    case AUDIO_VOICE:
        _audioVoice = value;
        return true;
    case AUDIO_VOLUME:
        _audioVolume = std::min(value, 100U);
        return true;
    case AUDIO_CONTROL:
        break;
    default:
        return fail("Write to unknown or read-only audio register " + hexValue(address));
    }

    if (_audioVoice >= AUDIO_VOICE_COUNT)
    {
        return fail("Invalid audio voice");
    }
    if (value == AUDIO_STOP)
    {
        _audioEndUs[_audioVoice] = 0;
        if (_audioOutput)
        {
            _audioOutput(_audioVoice, nullptr, 0, 0, 0, false);
        }
        return true;
    }

    const uint64_t bufferEnd = static_cast<uint64_t>(_audioSource) + _audioLength;
    if ((value != AUDIO_PLAY && value != AUDIO_LOOP) || _audioLength == 0 || _audioLength > AUDIO_MAX_BYTES ||
        _audioSource < RAM_BASE || bufferEnd > static_cast<uint64_t>(RAM_BASE) + _ram.size() ||
        _audioRate < 8000U || _audioRate > 48000U)
    {
        return fail("Invalid PCM audio command");
    }

    const bool loop = value == AUDIO_LOOP;
    const uint64_t duration = (static_cast<uint64_t>(_audioLength) * 1000000U + _audioRate - 1U) / _audioRate;
    const uint64_t now = audioTimeMicroseconds();
    _audioEndUs[_audioVoice] = loop || duration > std::numeric_limits<uint64_t>::max() - now
                                   ? std::numeric_limits<uint64_t>::max()
                                   : now + duration;
    _statistics.audioSamplesSubmitted[_audioVoice] += _audioLength;
    if (_audioOutput)
    {
        _audioOutput(_audioVoice, _ram.data() + (_audioSource - RAM_BASE), _audioLength, _audioRate, _audioVolume, loop);
    }
    return true;
}

uint64_t Machine::virtualMicroseconds() const
{
    constexpr uint64_t microsecondsPerSecond = 1000000U;
    if (_clockHz == 0U)
    {
        return 0U;
    }

    if (_clockHz % microsecondsPerSecond == 0U)
    {
        return _statistics.cycles / (_clockHz / microsecondsPerSecond);
    }

    const uint64_t wholeSeconds = _statistics.cycles / _clockHz;
    if (wholeSeconds > std::numeric_limits<uint64_t>::max() / microsecondsPerSecond)
    {
        return std::numeric_limits<uint64_t>::max();
    }

    const uint64_t remainingCycles = _statistics.cycles % _clockHz;
    const auto fractionalMicroseconds =
        static_cast<uint64_t>(static_cast<long double>(remainingCycles) *
                              static_cast<long double>(microsecondsPerSecond) / static_cast<long double>(_clockHz));
    return wholeSeconds * microsecondsPerSecond + fractionalMicroseconds;
}

bool Machine::readMapped(const uint32_t address, const unsigned width, uint32_t& value) const
{
    const uint64_t end = static_cast<uint64_t>(address) + width;
    const uint8_t* source;
    if (address >= ROM_BASE && end <= static_cast<uint64_t>(ROM_BASE) + ROM_SIZE)
    {
        source = _rom.data() + (address - ROM_BASE);
    }
    else if (address >= RAM_BASE && end <= static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        source = _ram.data() + (address - RAM_BASE);
    }
    else
    {
        return false;
    }

    value = 0;
    for (unsigned i = 0; i < width; ++i)
    {
        value |= static_cast<uint32_t>(source[i]) << (i * 8U);
    }
    return true;
}

bool Machine::readMemory(const uint32_t address, const unsigned width, uint32_t& value, const bool instructionFetch)
{
    if ((width == 2U && (address & 1U) != 0U) || (width == 4U && (address & 3U) != 0U))
    {
        return fail("Misaligned read at " + hexValue(address));
    }

    if (instructionFetch)
    {
        ++_statistics.instructionFetches;
    }
    else
    {
        ++_statistics.loads;
    }

    if (readMapped(address, width, value))
    {
        return true;
    }

    if (!instructionFetch && width == 4U && (address == UART_TXDATA || address == UART_STATUS))
    {
        ++_statistics.mmioReads;
        value = address == UART_STATUS ? 1U : 0U;
        return true;
    }

    if (!instructionFetch && width == 4U && address >= TIMER_BASE && address < TIMER_END)
    {
        ++_statistics.mmioReads;
        const uint64_t cycleCount = _statistics.cycles;
        const uint64_t timeUs = virtualMicroseconds();
        switch (address)
        {
        case TIMER_CYCLES_LOW:
            value = static_cast<uint32_t>(cycleCount);
            break;
        case TIMER_CYCLES_HIGH:
            value = static_cast<uint32_t>(cycleCount >> 32U);
            break;
        case TIMER_TIME_US_LOW:
            value = static_cast<uint32_t>(timeUs);
            break;
        case TIMER_TIME_US_HIGH:
            value = static_cast<uint32_t>(timeUs >> 32U);
            break;
        case TIMER_FREQUENCY_LOW:
            value = static_cast<uint32_t>(_clockHz);
            break;
        case TIMER_FREQUENCY_HIGH:
            value = static_cast<uint32_t>(_clockHz >> 32U);
            break;
        case TIMER_COMPARE_LOW:
            value = static_cast<uint32_t>(_timerCompare);
            break;
        case TIMER_COMPARE_HIGH:
            value = static_cast<uint32_t>(_timerCompare >> 32U);
            break;
        default:
            return fail("Read from unknown timer register " + hexValue(address));
        }
        return true;
    }

    if (!instructionFetch && width == 4U && address >= DISPLAY_BASE && address < DISPLAY_END)
    {
        ++_statistics.mmioReads;
        switch (address)
        {
        case DISPLAY_WIDTH_REGISTER:
            value = FRAMEBUFFER_WIDTH;
            break;
        case DISPLAY_HEIGHT_REGISTER:
            value = FRAMEBUFFER_HEIGHT;
            break;
        case DISPLAY_STRIDE_REGISTER:
            value = FRAMEBUFFER_STRIDE;
            break;
        case DISPLAY_FORMAT_REGISTER:
            value = DISPLAY_FORMAT_INDEXED8;
            break;
        case DISPLAY_FRAMEBUFFER_BASE_REGISTER:
            value = FRAMEBUFFER_BASE;
            break;
        case DISPLAY_PALETTE_BASE_REGISTER:
            value = PALETTE_BASE;
            break;
        default:
            return fail("Read from unknown display register " + hexValue(address));
        }
        return true;
    }

    const uint64_t end = static_cast<uint64_t>(address) + width;
    if (!instructionFetch && address >= PALETTE_BASE && end <= PALETTE_END)
    {
        ++_statistics.mmioReads;
        value = 0U;
        const std::size_t offset = address - PALETTE_BASE;
        for (unsigned i = 0; i < width; ++i)
        {
            value |= static_cast<uint32_t>(_palette[offset + i]) << (i * 8U);
        }
        return true;
    }

    if (!instructionFetch && address >= FRAMEBUFFER_BASE && end <= FRAMEBUFFER_END)
    {
        ++_statistics.mmioReads;
        ++_statistics.framebufferReads;
        _statistics.framebufferReadBytes += width;
        value = 0U;
        const std::size_t offset = address - FRAMEBUFFER_BASE;
        for (unsigned i = 0; i < width; ++i)
        {
            value |= static_cast<uint32_t>(_framebuffer[offset + i]) << (i * 8U);
        }
        return true;
    }

    if (!instructionFetch && width == 4U && address >= INPUT_BASE && address < INPUT_END)
    {
        ++_statistics.mmioReads;
        const MouseEvent* mouseEvent = _mouseQueueSize == 0U ? nullptr : &_mouseQueue[_mouseQueueHead];
        switch (address)
        {
        case INPUT_KEYBOARD_STATUS:
            value = static_cast<uint32_t>(_keyboardQueueSize) & KEYBOARD_STATUS_COUNT_MASK;
            if (_keyboardQueueOverflow)
            {
                value |= KEYBOARD_STATUS_OVERFLOW;
            }
            break;
        case INPUT_KEYBOARD_EVENT:
            value = 0U;
            if (_keyboardQueueSize != 0U)
            {
                value = _keyboardQueue[_keyboardQueueHead];
                _keyboardQueueHead = (_keyboardQueueHead + 1U) % _keyboardQueue.size();
                --_keyboardQueueSize;
            }
            break;
        case INPUT_MOUSE_X:
            value = mouseEvent == nullptr ? _mouseX : mouseEvent->x;
            break;
        case INPUT_MOUSE_Y:
            value = mouseEvent == nullptr ? _mouseY : mouseEvent->y;
            break;
        case INPUT_MOUSE_BUTTONS:
            value = mouseEvent == nullptr ? _mouseButtons : mouseEvent->buttons;
            break;
        case INPUT_MOUSE_WHEEL:
            value = _mouseWheel;
            break;
        case INPUT_MOUSE_SEQUENCE:
            value = mouseEvent == nullptr ? _mouseSequence : mouseEvent->sequence;
            break;
        case INPUT_CONTROL:
            value = 0U;
            break;
        default:
            return fail("Read from unknown input register " + hexValue(address));
        }
        return true;
    }

    if (!instructionFetch && address >= BLITTER_BASE && address < BLITTER_END)
    {
        if (width != 4U)
        {
            return fail("Blitter registers require 32-bit reads");
        }
        ++_statistics.mmioReads;
        switch (address)
        {
        case BLITTER_SOURCE:
            value = _blitterSource;
            break;
        case BLITTER_DESTINATION:
            value = _blitterDestination;
            break;
        case BLITTER_SOURCE_STRIDE:
            value = _blitterSourceStride;
            break;
        case BLITTER_DESTINATION_STRIDE:
            value = _blitterDestinationStride;
            break;
        case BLITTER_WIDTH:
            value = _blitterWidth;
            break;
        case BLITTER_HEIGHT:
            value = _blitterHeight;
            break;
        case BLITTER_COLOR:
            value = _blitterColor;
            break;
        case BLITTER_TRANSPARENT_COLOR:
            value = _blitterTransparentColor;
            break;
        case BLITTER_COMMAND:
            value = _blitterActiveCommand;
            break;
        case BLITTER_STATUS:
            value = _blitterBusy ? BLITTER_STATUS_BUSY : 0U;
            break;
        case BLITTER_TRANSFORM_SOURCE:
            value = _blitterTransformSource;
            break;
        case BLITTER_TRANSFORM_STRIDE:
            value = _blitterTransformStride;
            break;
        default:
            return fail("Read from unknown blitter register " + hexValue(address));
        }
        return true;
    }

    if (!instructionFetch && address >= STORAGE_BASE && address < STORAGE_END)
    {
        if (width != 4U)
        {
            return fail("Storage registers require 32-bit reads");
        }
        ++_statistics.mmioReads;
        switch (address)
        {
        case STORAGE_SECTOR_LOW:
            value = static_cast<uint32_t>(_storageSector);
            break;
        case STORAGE_SECTOR_HIGH:
            value = static_cast<uint32_t>(_storageSector >> 32U);
            break;
        case STORAGE_DESTINATION:
            value = _storageDestination;
            break;
        case STORAGE_COUNT:
            value = _storageCount;
            break;
        case STORAGE_COMMAND:
            value = _storageActiveCommand;
            break;
        case STORAGE_STATUS:
            value = _storageImage.empty() ? 0U : STORAGE_STATUS_PRESENT;
            if (_storageBusy)
            {
                value |= STORAGE_STATUS_BUSY;
            }
            if (_storageError != STORAGE_ERROR_NONE)
            {
                value |= STORAGE_STATUS_ERROR;
            }
            if (_storagePioDataReady)
            {
                value |= STORAGE_STATUS_DATA_READY;
            }
            break;
        case STORAGE_SECTOR_SIZE_REGISTER:
            value = STORAGE_SECTOR_SIZE;
            break;
        case STORAGE_SECTOR_COUNT_LOW:
            value = static_cast<uint32_t>(storageSectorCount());
            break;
        case STORAGE_SECTOR_COUNT_HIGH:
            value = static_cast<uint32_t>(storageSectorCount() >> 32U);
            break;
        case STORAGE_ERROR:
            value = _storageError;
            break;
        case STORAGE_INTERRUPT_ENABLE:
            value = _storageInterruptEnabled ? STORAGE_INTERRUPT_COMPLETION : 0U;
            break;
        case STORAGE_INTERRUPT_STATUS:
            value = _storageInterruptPending ? STORAGE_INTERRUPT_COMPLETION : 0U;
            break;
        case STORAGE_PIO_DATA:
            if (_storageActiveCommand != STORAGE_COMMAND_READ_PIO || !_storagePioDataReady)
            {
                value = 0U;
                setStorageError(STORAGE_ERROR_DATA_UNAVAILABLE);
                break;
            }
            value = _storagePioData;
            _storagePioDataReady = false;
            ++_storageTransferOffset;
            break;
        case STORAGE_PIO_REMAINING:
            value = _storageActiveCommand == STORAGE_COMMAND_READ_PIO
                        ? static_cast<uint32_t>(static_cast<uint64_t>(_storageCount) * STORAGE_SECTOR_SIZE -
                                                _storageTransferOffset)
                        : 0U;
            break;
        default:
            return fail("Read from unknown storage register " + hexValue(address));
        }
        return true;
    }

    if (address == AUDIO_STATUS && width == 4U)
    {
        ++_statistics.mmioReads;
        value = AUDIO_PRESENT;
        if (_audioVoice < AUDIO_VOICE_COUNT && audioTimeMicroseconds() < _audioEndUs[_audioVoice])
        {
            value |= AUDIO_BUSY;
        }
        return true;
    }

    return fail("Read from unmapped address " + hexValue(address));
}

bool Machine::writeMemory(const uint32_t address, const unsigned width, const uint32_t value)
{
    if ((width == 2U && (address & 1U) != 0U) || (width == 4U && (address & 3U) != 0U))
    {
        return fail("Misaligned write at " + hexValue(address));
    }

    ++_statistics.stores;
    const uint64_t end = static_cast<uint64_t>(address) + width;
    if (address >= RAM_BASE && end <= static_cast<uint64_t>(RAM_BASE) + _ram.size())
    {
        if (_stackDiagnosticsAvailable && address < DEFAULT_STACK_BOTTOM && end > STACK_GUARD_BASE)
        {
            _stackGuardViolated = true;
            return fail("Write to stack guard at " + hexValue(address));
        }
        uint8_t* destination = _ram.data() + (address - RAM_BASE);
        for (unsigned i = 0; i < width; ++i)
        {
            destination[i] = static_cast<uint8_t>(value >> (i * 8U));
        }
        return true;
    }

    if (address == UART_TXDATA)
    {
        ++_statistics.mmioWrites;
        if (_uartOutput)
        {
            _uartOutput(static_cast<uint8_t>(value));
        }
        return true;
    }

    if (width == 4U && (address == TIMER_COMPARE_LOW || address == TIMER_COMPARE_HIGH))
    {
        ++_statistics.mmioWrites;
        if (address == TIMER_COMPARE_LOW)
        {
            _timerCompare = (_timerCompare & 0xffffffff00000000ULL) | value;
        }
        else
        {
            _timerCompare = (_timerCompare & 0xffffffffULL) | (static_cast<uint64_t>(value) << 32U);
        }
        return true;
    }

    if (address >= TIMER_BASE && address < TIMER_END)
    {
        return fail("Write to read-only timer register at " + hexValue(address));
    }

    if (width == 4U && address == DISPLAY_PRESENT_REGISTER)
    {
        ++_statistics.mmioWrites;
        _framePresentationPending = true;
        return true;
    }

    if (address >= DISPLAY_BASE && address < DISPLAY_END)
    {
        return fail("Write to read-only display register at " + hexValue(address));
    }

    if (address >= PALETTE_BASE && end <= PALETTE_END)
    {
        ++_statistics.mmioWrites;
        const std::size_t offset = address - PALETTE_BASE;
        for (unsigned i = 0; i < width; ++i)
        {
            _palette[offset + i] = static_cast<uint8_t>(value >> (i * 8U));
        }
        return true;
    }

    if (address >= FRAMEBUFFER_BASE && end <= FRAMEBUFFER_END)
    {
        ++_statistics.mmioWrites;
        ++_statistics.framebufferWrites;
        _statistics.framebufferWrittenBytes += width;
        const std::size_t offset = address - FRAMEBUFFER_BASE;
        for (unsigned i = 0; i < width; ++i)
        {
            _framebuffer[offset + i] = static_cast<uint8_t>(value >> (i * 8U));
        }
        return true;
    }

    if (width == 4U && address == INPUT_CONTROL)
    {
        ++_statistics.mmioWrites;
        if ((value & INPUT_CONTROL_CLEAR_KEYBOARD) != 0U)
        {
            _keyboardQueueHead = 0U;
            _keyboardQueueSize = 0U;
        }
        if ((value & INPUT_CONTROL_CLEAR_OVERFLOW) != 0U)
        {
            _keyboardQueueOverflow = false;
        }
        if ((value & INPUT_CONTROL_CLEAR_WHEEL) != 0U)
        {
            _mouseWheel = 0U;
        }
        if ((value & INPUT_CONTROL_NEXT_MOUSE) != 0U && _mouseQueueSize != 0U)
        {
            _mouseQueueHead = (_mouseQueueHead + 1U) % _mouseQueue.size();
            --_mouseQueueSize;
        }
        return true;
    }

    if (address >= INPUT_BASE && address < INPUT_END)
    {
        return fail("Write to read-only input register at " + hexValue(address));
    }

    if (address >= BLITTER_BASE && address < BLITTER_END)
    {
        if (width != 4U)
        {
            return fail("Blitter registers require 32-bit writes");
        }
        if (address == BLITTER_STATUS)
        {
            return fail("Write to read-only blitter status register");
        }
        if (_blitterBusy && address != BLITTER_COMMAND)
        {
            return fail("Blitter register write while busy");
        }

        ++_statistics.mmioWrites;
        switch (address)
        {
        case BLITTER_SOURCE:
            _blitterSource = value;
            return true;
        case BLITTER_DESTINATION:
            _blitterDestination = value;
            return true;
        case BLITTER_SOURCE_STRIDE:
            _blitterSourceStride = value;
            return true;
        case BLITTER_DESTINATION_STRIDE:
            _blitterDestinationStride = value;
            return true;
        case BLITTER_WIDTH:
            _blitterWidth = value;
            return true;
        case BLITTER_HEIGHT:
            _blitterHeight = value;
            return true;
        case BLITTER_COLOR:
            _blitterColor = static_cast<uint8_t>(value);
            return true;
        case BLITTER_TRANSPARENT_COLOR:
            _blitterTransparentColor = static_cast<uint8_t>(value);
            return true;
        case BLITTER_TRANSFORM_SOURCE:
            _blitterTransformSource = value;
            return true;
        case BLITTER_TRANSFORM_STRIDE:
            _blitterTransformStride = value;
            return true;
        case BLITTER_COMMAND:
            return startBlitter(value);
        default:
            return fail("Write to unknown blitter register " + hexValue(address));
        }
    }

    if (address >= STORAGE_BASE && address < STORAGE_END)
    {
        if (width != 4U)
        {
            return fail("Storage registers require 32-bit writes");
        }
        if (address == STORAGE_STATUS || address == STORAGE_SECTOR_SIZE_REGISTER ||
            address == STORAGE_SECTOR_COUNT_LOW || address == STORAGE_SECTOR_COUNT_HIGH || address == STORAGE_ERROR ||
            address == STORAGE_PIO_DATA || address == STORAGE_PIO_REMAINING)
        {
            return fail("Write to read-only storage register at " + hexValue(address));
        }

        ++_statistics.mmioWrites;
        if (_storageBusy && address != STORAGE_COMMAND && address != STORAGE_INTERRUPT_ENABLE &&
            address != STORAGE_INTERRUPT_STATUS)
        {
            setStorageError(STORAGE_ERROR_BUSY);
            return true;
        }
        switch (address)
        {
        case STORAGE_SECTOR_LOW:
            _storageSector = (_storageSector & 0xffffffff00000000ULL) | value;
            return true;
        case STORAGE_SECTOR_HIGH:
            _storageSector = (_storageSector & 0xffffffffULL) | (static_cast<uint64_t>(value) << 32U);
            return true;
        case STORAGE_DESTINATION:
            _storageDestination = value;
            return true;
        case STORAGE_COUNT:
            _storageCount = value;
            return true;
        case STORAGE_COMMAND:
            return startStorage(value);
        case STORAGE_INTERRUPT_ENABLE:
            _storageInterruptEnabled = (value & STORAGE_INTERRUPT_COMPLETION) != 0U;
            return true;
        case STORAGE_INTERRUPT_STATUS:
            if ((value & STORAGE_INTERRUPT_COMPLETION) != 0U)
            {
                _storageInterruptPending = false;
            }
            return true;
        default:
            return fail("Write to unknown storage register " + hexValue(address));
        }
    }

    if (address >= AUDIO_BASE && address < AUDIO_END)
    {
        if (width != 4U)
        {
            return fail("Audio registers require 32-bit writes");
        }
        ++_statistics.mmioWrites;
        return writeAudio(address, value);
    }

    if (address >= ROM_BASE && end <= static_cast<uint64_t>(ROM_BASE) + ROM_SIZE)
    {
        return fail("Write to read-only ROM at " + hexValue(address));
    }

    return fail("Write to unmapped address " + hexValue(address));
}

bool Machine::writeRegister(const uint32_t index, const uint32_t value)
{
    if (index != 0U)
    {
        _registers[index] = value;
    }
    return true;
}

bool Machine::fail(const std::string& message)
{
    _stopReason = StopReason::fault;
    _error = message;
    return false;
}

bool Machine::executeMExtension(const uint32_t instruction, const uint32_t rd, const uint32_t rs1, const uint32_t rs2)
{
    if (!_enableMExtension)
    {
        return fail("RV32M instruction encountered while the M extension is disabled");
    }

    const uint32_t operation = (instruction >> 12U) & 0x7U;
    const uint32_t lhs = _registers[rs1];
    const uint32_t rhs = _registers[rs2];
    uint32_t result;

    switch (operation)
    {
    case 0: // MUL
        result = lhs * rhs;
        break;
    case 1:
    { // MULH
        const int64_t product =
            static_cast<int64_t>(static_cast<int32_t>(lhs)) * static_cast<int64_t>(static_cast<int32_t>(rhs));
        result = static_cast<uint32_t>(static_cast<uint64_t>(product) >> 32U);
        break;
    }
    case 2:
    { // MULHSU
        const int64_t product = static_cast<int64_t>(static_cast<int32_t>(lhs)) * static_cast<int64_t>(rhs);
        result = static_cast<uint32_t>(static_cast<uint64_t>(product) >> 32U);
        break;
    }
    case 3:
    { // MULHU
        const uint64_t product = static_cast<uint64_t>(lhs) * rhs;
        result = static_cast<uint32_t>(product >> 32U);
        break;
    }
    case 4: // DIV
        if (rhs == 0U)
        {
            result = std::numeric_limits<uint32_t>::max();
        }
        else if (lhs == 0x80000000U && rhs == 0xffffffffU)
        {
            result = lhs;
        }
        else
        {
            result = static_cast<uint32_t>(static_cast<int32_t>(lhs) / static_cast<int32_t>(rhs));
        }
        break;
    case 5: // DIVU
        result = rhs == 0U ? std::numeric_limits<uint32_t>::max() : lhs / rhs;
        break;
    case 6: // REM
        if (rhs == 0U)
        {
            result = lhs;
        }
        else if (lhs == 0x80000000U && rhs == 0xffffffffU)
        {
            result = 0;
        }
        else
        {
            result = static_cast<uint32_t>(static_cast<int32_t>(lhs) % static_cast<int32_t>(rhs));
        }
        break;
    case 7: // REMU
        result = rhs == 0U ? lhs : lhs % rhs;
        break;
    default:
        return fail("Unknown RV32M instruction");
    }

    return writeRegister(rd, result);
}

bool Machine::step()
{
    if (_stopReason != StopReason::none)
    {
        return false;
    }
    if ((_mstatus & MSTATUS_MIE) != 0U && (_mie & MIE_MEIE) != 0U && storageExternalInterruptPending())
    {
        enterMachineInterrupt(MACHINE_EXTERNAL_INTERRUPT_CAUSE);
        ++_statistics.machineExternalInterrupts;
    }
    else if ((_mstatus & MSTATUS_MIE) != 0U && (_mie & MIE_MTIE) != 0U && timerInterruptPending())
    {
        enterMachineInterrupt(MACHINE_TIMER_INTERRUPT_CAUSE);
        ++_statistics.machineTimerInterrupts;
    }
    if ((_pc & 3U) != 0U)
    {
        return fail("Misaligned instruction address " + hexValue(_pc));
    }

    uint32_t instruction = 0;
    if (!readMemory(_pc, 4, instruction, true))
    {
        return false;
    }

    const uint32_t instructionPc = _pc;
    _lastInstructionAddress = instructionPc;
    const uint32_t opcode = instruction & 0x7fU;
    const uint32_t rd = (instruction >> 7U) & 0x1fU;
    const uint32_t funct3 = (instruction >> 12U) & 0x7U;
    const uint32_t rs1 = (instruction >> 15U) & 0x1fU;
    const uint32_t rs2 = (instruction >> 20U) & 0x1fU;
    const uint32_t funct7 = instruction >> 25U;
    _pc += 4U;

    bool succeeded = true;
    uint64_t idleCyclesAfterInstruction = 0U;
    InstructionKind instructionKind = InstructionKind::ILLEGAL;
    switch (opcode)
    {
    case 0x37: // LUI
        instructionKind = InstructionKind::LUI;
        writeRegister(rd, instruction & 0xfffff000U);
        break;
    case 0x17: // AUIPC
        instructionKind = InstructionKind::AUIPC;
        writeRegister(rd, instructionPc + (instruction & 0xfffff000U));
        break;
    case 0x6f:
    { // JAL
        instructionKind = InstructionKind::JAL;
        uint32_t immediate = ((instruction >> 31U) & 0x1U) << 20U;
        immediate |= ((instruction >> 12U) & 0xffU) << 12U;
        immediate |= ((instruction >> 20U) & 0x1U) << 11U;
        immediate |= ((instruction >> 21U) & 0x3ffU) << 1U;
        const uint32_t destination = instructionPc + static_cast<uint32_t>(signExtend(immediate, 21));
        if ((destination & 3U) != 0U)
        {
            succeeded = fail("Misaligned JAL destination " + hexValue(destination));
            break;
        }
        writeRegister(rd, _pc);
        _pc = destination;
        break;
    }
    case 0x67:
    { // JALR
        if (funct3 != 0U)
        {
            succeeded = fail("Invalid JALR funct3");
            break;
        }
        instructionKind = InstructionKind::JALR;
        const int32_t immediate = signExtend(instruction >> 20U, 12);
        const uint32_t destination = (_registers[rs1] + static_cast<uint32_t>(immediate)) & ~uint32_t{1};
        if ((destination & 3U) != 0U)
        {
            succeeded = fail("Misaligned JALR destination " + hexValue(destination));
            break;
        }
        writeRegister(rd, _pc);
        _pc = destination;
        break;
    }
    case 0x63:
    { // BRANCH
        uint32_t immediate = ((instruction >> 31U) & 0x1U) << 12U;
        immediate |= ((instruction >> 7U) & 0x1U) << 11U;
        immediate |= ((instruction >> 25U) & 0x3fU) << 5U;
        immediate |= ((instruction >> 8U) & 0xfU) << 1U;
        bool takeBranch = false;
        switch (funct3)
        {
        case 0:
            instructionKind = InstructionKind::BEQ;
            takeBranch = _registers[rs1] == _registers[rs2];
            break;
        case 1:
            instructionKind = InstructionKind::BNE;
            takeBranch = _registers[rs1] != _registers[rs2];
            break;
        case 4:
            instructionKind = InstructionKind::BLT;
            takeBranch = static_cast<int32_t>(_registers[rs1]) < static_cast<int32_t>(_registers[rs2]);
            break;
        case 5:
            instructionKind = InstructionKind::BGE;
            takeBranch = static_cast<int32_t>(_registers[rs1]) >= static_cast<int32_t>(_registers[rs2]);
            break;
        case 6:
            instructionKind = InstructionKind::BLTU;
            takeBranch = _registers[rs1] < _registers[rs2];
            break;
        case 7:
            instructionKind = InstructionKind::BGEU;
            takeBranch = _registers[rs1] >= _registers[rs2];
            break;
        default:
            succeeded = fail("Invalid branch funct3");
            break;
        }
        if (succeeded)
        {
            ++_statistics.branches;
            if (takeBranch)
            {
                ++_statistics.branchesTaken;
            }
        }
        if (succeeded && takeBranch)
        {
            const uint32_t destination = instructionPc + static_cast<uint32_t>(signExtend(immediate, 13));
            if ((destination & 3U) != 0U)
            {
                succeeded = fail("Misaligned branch destination " + hexValue(destination));
            }
            else
            {
                _pc = destination;
            }
        }
        break;
    }
    case 0x03:
    { // LOAD
        const uint32_t address = _registers[rs1] + static_cast<uint32_t>(signExtend(instruction >> 20U, 12));
        uint32_t value = 0;
        unsigned width = 0;
        switch (funct3)
        {
        case 0:
            instructionKind = InstructionKind::LB;
            width = 1;
            break;
        case 4:
            instructionKind = InstructionKind::LBU;
            width = 1;
            break;
        case 1:
            instructionKind = InstructionKind::LH;
            width = 2;
            break;
        case 5:
            instructionKind = InstructionKind::LHU;
            width = 2;
            break;
        case 2:
            instructionKind = InstructionKind::LW;
            width = 4;
            break;
        default:
            succeeded = fail("Invalid load funct3");
            break;
        }
        if (succeeded && readMemory(address, width, value, false))
        {
            if (funct3 == 0U)
            {
                value = static_cast<uint32_t>(signExtend(value, 8));
            }
            else if (funct3 == 1U)
            {
                value = static_cast<uint32_t>(signExtend(value, 16));
            }
            writeRegister(rd, value);
        }
        else if (succeeded)
        {
            succeeded = false;
        }
        break;
    }
    case 0x23:
    { // STORE
        const uint32_t immediate = ((instruction >> 25U) << 5U) | ((instruction >> 7U) & 0x1fU);
        const uint32_t address = _registers[rs1] + static_cast<uint32_t>(signExtend(immediate, 12));
        unsigned width = 0;
        if (funct3 == 0U)
        {
            instructionKind = InstructionKind::SB;
            width = 1;
        }
        else if (funct3 == 1U)
        {
            instructionKind = InstructionKind::SH;
            width = 2;
        }
        else if (funct3 == 2U)
        {
            instructionKind = InstructionKind::SW;
            width = 4;
        }
        else
        {
            succeeded = fail("Invalid store funct3");
        }
        if (succeeded)
        {
            succeeded = writeMemory(address, width, _registers[rs2]);
        }
        break;
    }
    case 0x13:
    { // OP-IMM
        const int32_t immediate = signExtend(instruction >> 20U, 12);
        uint32_t result = 0;
        switch (funct3)
        {
        case 0:
            instructionKind = InstructionKind::ADDI;
            result = _registers[rs1] + static_cast<uint32_t>(immediate);
            break;
        case 2:
            instructionKind = InstructionKind::SLTI;
            result = static_cast<int32_t>(_registers[rs1]) < immediate ? 1U : 0U;
            break;
        case 3:
            instructionKind = InstructionKind::SLTIU;
            result = _registers[rs1] < static_cast<uint32_t>(immediate) ? 1U : 0U;
            break;
        case 4:
            instructionKind = InstructionKind::XORI;
            result = _registers[rs1] ^ static_cast<uint32_t>(immediate);
            break;
        case 6:
            instructionKind = InstructionKind::ORI;
            result = _registers[rs1] | static_cast<uint32_t>(immediate);
            break;
        case 7:
            instructionKind = InstructionKind::ANDI;
            result = _registers[rs1] & static_cast<uint32_t>(immediate);
            break;
        case 1:
            if (funct7 != 0U)
            {
                succeeded = fail("Invalid SLLI encoding");
            }
            else
            {
                instructionKind = InstructionKind::SLLI;
                result = _registers[rs1] << rs2;
            }
            break;
        case 5:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::SRLI;
                result = _registers[rs1] >> rs2;
            }
            else if (funct7 == 0x20U)
            {
                instructionKind = InstructionKind::SRAI;
                result = static_cast<uint32_t>(static_cast<int32_t>(_registers[rs1]) >> rs2);
            }
            else
            {
                succeeded = fail("Invalid right-shift immediate encoding");
            }
            break;
        default:
            succeeded = fail("Invalid OP-IMM funct3");
            break;
        }
        if (succeeded)
        {
            writeRegister(rd, result);
        }
        break;
    }
    case 0x33:
    { // OP or M
        if (funct7 == 0x01U)
        {
            instructionKind = static_cast<InstructionKind>(static_cast<std::size_t>(InstructionKind::MUL) + funct3);
            succeeded = executeMExtension(instruction, rd, rs1, rs2);
            break;
        }

        uint32_t result = 0;
        switch (funct3)
        {
        case 0:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::ADD;
                result = _registers[rs1] + _registers[rs2];
            }
            else if (funct7 == 0x20U)
            {
                instructionKind = InstructionKind::SUB;
                result = _registers[rs1] - _registers[rs2];
            }
            else
            {
                succeeded = fail("Invalid ADD/SUB encoding");
            }
            break;
        case 1:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::SLL;
                result = _registers[rs1] << (_registers[rs2] & 31U);
            }
            else
            {
                succeeded = fail("Invalid SLL encoding");
            }
            break;
        case 2:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::SLT;
                result = static_cast<int32_t>(_registers[rs1]) < static_cast<int32_t>(_registers[rs2]) ? 1U : 0U;
            }
            else
            {
                succeeded = fail("Invalid SLT encoding");
            }
            break;
        case 3:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::SLTU;
                result = _registers[rs1] < _registers[rs2] ? 1U : 0U;
            }
            else
            {
                succeeded = fail("Invalid SLTU encoding");
            }
            break;
        case 4:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::XOR;
                result = _registers[rs1] ^ _registers[rs2];
            }
            else
            {
                succeeded = fail("Invalid XOR encoding");
            }
            break;
        case 5:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::SRL;
                result = _registers[rs1] >> (_registers[rs2] & 31U);
            }
            else if (funct7 == 0x20U)
            {
                instructionKind = InstructionKind::SRA;
                result = static_cast<uint32_t>(static_cast<int32_t>(_registers[rs1]) >> (_registers[rs2] & 31U));
            }
            else
            {
                succeeded = fail("Invalid SRL/SRA encoding");
            }
            break;
        case 6:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::OR;
                result = _registers[rs1] | _registers[rs2];
            }
            else
            {
                succeeded = fail("Invalid OR encoding");
            }
            break;
        case 7:
            if (funct7 == 0U)
            {
                instructionKind = InstructionKind::AND;
                result = _registers[rs1] & _registers[rs2];
            }
            else
            {
                succeeded = fail("Invalid AND encoding");
            }
            break;
        default:
            succeeded = fail("Invalid OP funct3");
            break;
        }
        if (succeeded)
        {
            writeRegister(rd, result);
        }
        break;
    }
    case 0x0f: // FENCE
        if (funct3 != 0U)
        {
            succeeded = fail("Unsupported FENCE encoding");
        }
        else
        {
            instructionKind = InstructionKind::FENCE;
        }
        break;
    case 0x73: // SYSTEM
        if (instruction == 0x00000073U)
        {
            instructionKind = InstructionKind::ECALL;
            _stopReason = StopReason::ecall;
            succeeded = false;
        }
        else if (instruction == 0x00100073U)
        {
            instructionKind = InstructionKind::EBREAK;
            _stopReason = StopReason::ebreak;
            succeeded = false;
        }
        else if (instruction == 0x30200073U)
        {
            instructionKind = InstructionKind::MRET;
            const bool restoreInterruptEnable = (_mstatus & MSTATUS_MPIE) != 0U;
            _mstatus =
                (_mstatus & ~(MSTATUS_MIE | MSTATUS_MPIE | MSTATUS_MPP_MASK)) | MSTATUS_MPIE | MSTATUS_MPP_MACHINE;
            if (restoreInterruptEnable)
            {
                _mstatus |= MSTATUS_MIE;
            }
            _pc = _mepc;
        }
        else if (instruction == 0x10500073U)
        {
            instructionKind = InstructionKind::WFI;
            const uint64_t cyclesAfterInstruction = _statistics.cycles == std::numeric_limits<uint64_t>::max()
                                                        ? _statistics.cycles
                                                        : _statistics.cycles + 1U;
            uint64_t nextWakeCycle = std::numeric_limits<uint64_t>::max();
            if ((_mstatus & MSTATUS_MIE) != 0U && (_mie & MIE_MTIE) != 0U &&
                _timerCompare != std::numeric_limits<uint64_t>::max() && _timerCompare > cyclesAfterInstruction)
            {
                nextWakeCycle = _timerCompare;
            }
            if ((_mstatus & MSTATUS_MIE) != 0U && (_mie & MIE_MEIE) != 0U && _storageInterruptEnabled && _storageBusy &&
                _storageActiveCommand == STORAGE_COMMAND_READ)
            {
                const uint64_t byteCount = static_cast<uint64_t>(_storageCount) * STORAGE_SECTOR_SIZE;
                const uint64_t remainingCycles = byteCount - _storageTransferOffset;
                const uint64_t completionCycle =
                    remainingCycles > std::numeric_limits<uint64_t>::max() - _statistics.cycles
                        ? std::numeric_limits<uint64_t>::max()
                        : _statistics.cycles + remainingCycles;
                nextWakeCycle = std::min(nextWakeCycle, completionCycle);
            }
            if (nextWakeCycle > cyclesAfterInstruction && nextWakeCycle != std::numeric_limits<uint64_t>::max())
            {
                idleCyclesAfterInstruction = nextWakeCycle - cyclesAfterInstruction;
            }
        }
        else if (funct3 != 0U)
        {
            const uint32_t csrAddress = instruction >> 20U;
            const uint32_t source = funct3 >= 5U ? rs1 : _registers[rs1];
            uint32_t previous = 0U;
            succeeded = readCsr(csrAddress, previous);
            bool write = false;
            uint32_t replacement = previous;
            if (succeeded)
            {
                switch (funct3)
                {
                case 1:
                    instructionKind = InstructionKind::CSRRW;
                    replacement = source;
                    write = true;
                    break;
                case 2:
                    instructionKind = InstructionKind::CSRRS;
                    replacement = previous | source;
                    write = rs1 != 0U;
                    break;
                case 3:
                    instructionKind = InstructionKind::CSRRC;
                    replacement = previous & ~source;
                    write = rs1 != 0U;
                    break;
                case 5:
                    instructionKind = InstructionKind::CSRRWI;
                    replacement = source;
                    write = true;
                    break;
                case 6:
                    instructionKind = InstructionKind::CSRRSI;
                    replacement = previous | source;
                    write = source != 0U;
                    break;
                case 7:
                    instructionKind = InstructionKind::CSRRCI;
                    replacement = previous & ~source;
                    write = source != 0U;
                    break;
                default:
                    succeeded = fail("Invalid CSR funct3");
                    break;
                }
            }
            if (succeeded && write)
            {
                succeeded = writeCsr(csrAddress, replacement);
            }
            if (succeeded)
            {
                writeRegister(rd, previous);
            }
        }
        else
        {
            succeeded = fail("Unsupported SYSTEM instruction " + hexValue(instruction));
        }
        break;
    default:
        succeeded = fail("Illegal instruction " + hexValue(instruction) + " at " + hexValue(instructionPc));
        break;
    }

    _registers[0] = 0;
    ++_statistics.instructionCounts[static_cast<std::size_t>(instructionKind)];
    ++_statistics.instructions;
    ++_statistics.cycles;
    tickDevices();
    advanceIdleCycles(idleCyclesAfterInstruction);
    if (succeeded)
    {
        succeeded = observeStackPointer();
    }
    if (succeeded && _framePresentationPending)
    {
        _statistics.frameInstructions.push_back(_statistics.instructions - _lastFrameInstruction);
        _statistics.frameCycles.push_back(_statistics.cycles - _lastFrameCycle);
        _lastFrameInstruction = _statistics.instructions;
        _lastFrameCycle = _statistics.cycles;
        ++_statistics.framesPresented;
        _framePresentationPending = false;
    }
    return succeeded;
}
} // namespace riscv32
