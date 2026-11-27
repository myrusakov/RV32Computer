#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace riscv32
{
constexpr uint32_t ROM_BASE = 0x00000000U;
constexpr uint32_t ROM_SIZE = 64U * 1024U;
constexpr uint32_t UART_BASE = 0x10000000U;
constexpr uint32_t UART_TXDATA = UART_BASE;
constexpr uint32_t UART_STATUS = UART_BASE + 4U;
constexpr uint32_t TIMER_BASE = 0x10001000U;
constexpr uint32_t TIMER_CYCLES_LOW = TIMER_BASE;
constexpr uint32_t TIMER_CYCLES_HIGH = TIMER_BASE + 4U;
constexpr uint32_t TIMER_TIME_US_LOW = TIMER_BASE + 8U;
constexpr uint32_t TIMER_TIME_US_HIGH = TIMER_BASE + 12U;
constexpr uint32_t TIMER_FREQUENCY_LOW = TIMER_BASE + 16U;
constexpr uint32_t TIMER_FREQUENCY_HIGH = TIMER_BASE + 20U;
constexpr uint32_t TIMER_COMPARE_LOW = TIMER_BASE + 24U;
constexpr uint32_t TIMER_COMPARE_HIGH = TIMER_BASE + 28U;
constexpr uint32_t TIMER_END = TIMER_BASE + 32U;
constexpr uint32_t DISPLAY_BASE = 0x10002000U;
constexpr uint32_t DISPLAY_WIDTH_REGISTER = DISPLAY_BASE;
constexpr uint32_t DISPLAY_HEIGHT_REGISTER = DISPLAY_BASE + 4U;
constexpr uint32_t DISPLAY_STRIDE_REGISTER = DISPLAY_BASE + 8U;
constexpr uint32_t DISPLAY_FORMAT_REGISTER = DISPLAY_BASE + 12U;
constexpr uint32_t DISPLAY_FRAMEBUFFER_BASE_REGISTER = DISPLAY_BASE + 16U;
constexpr uint32_t DISPLAY_PALETTE_BASE_REGISTER = DISPLAY_BASE + 20U;
constexpr uint32_t DISPLAY_PRESENT_REGISTER = DISPLAY_BASE + 24U;
constexpr uint32_t DISPLAY_END = DISPLAY_BASE + 28U;
constexpr uint32_t PALETTE_BASE = 0x10003000U;
constexpr std::size_t PALETTE_ENTRY_COUNT = 256U;
constexpr std::size_t PALETTE_SIZE = PALETTE_ENTRY_COUNT * sizeof(uint32_t);
constexpr uint32_t PALETTE_END = PALETTE_BASE + static_cast<uint32_t>(PALETTE_SIZE);
constexpr uint32_t FRAMEBUFFER_BASE = 0x20000000U;
constexpr uint32_t FRAMEBUFFER_WIDTH = 640U;
constexpr uint32_t FRAMEBUFFER_HEIGHT = 480U;
constexpr uint32_t FRAMEBUFFER_STRIDE = FRAMEBUFFER_WIDTH;
constexpr std::size_t FRAMEBUFFER_SIZE = static_cast<std::size_t>(FRAMEBUFFER_STRIDE) * FRAMEBUFFER_HEIGHT;
constexpr uint32_t FRAMEBUFFER_END = FRAMEBUFFER_BASE + static_cast<uint32_t>(FRAMEBUFFER_SIZE);
constexpr uint32_t DISPLAY_FORMAT_INDEXED8 = 1U;
constexpr uint32_t INPUT_BASE = 0x10004000U;
constexpr uint32_t INPUT_KEYBOARD_STATUS = INPUT_BASE;
constexpr uint32_t INPUT_KEYBOARD_EVENT = INPUT_BASE + 4U;
constexpr uint32_t INPUT_MOUSE_X = INPUT_BASE + 8U;
constexpr uint32_t INPUT_MOUSE_Y = INPUT_BASE + 12U;
constexpr uint32_t INPUT_MOUSE_BUTTONS = INPUT_BASE + 16U;
constexpr uint32_t INPUT_MOUSE_WHEEL = INPUT_BASE + 20U;
constexpr uint32_t INPUT_MOUSE_SEQUENCE = INPUT_BASE + 24U;
constexpr uint32_t INPUT_CONTROL = INPUT_BASE + 28U;
constexpr uint32_t INPUT_END = INPUT_BASE + 32U;
constexpr std::size_t KEYBOARD_QUEUE_CAPACITY = 64U;
constexpr std::size_t MOUSE_QUEUE_CAPACITY = 64U;
constexpr uint32_t KEYBOARD_STATUS_COUNT_MASK = 0xffU;
constexpr uint32_t KEYBOARD_STATUS_OVERFLOW = 1U << 31U;
constexpr uint32_t KEY_EVENT_CODE_MASK = 0xffffU;
constexpr uint32_t KEY_EVENT_PRESSED = 1U << 16U;
constexpr uint32_t KEY_EVENT_REPEAT = 1U << 17U;
constexpr uint32_t INPUT_CONTROL_CLEAR_KEYBOARD = 1U;
constexpr uint32_t INPUT_CONTROL_CLEAR_OVERFLOW = 1U << 1U;
constexpr uint32_t INPUT_CONTROL_CLEAR_WHEEL = 1U << 2U;
constexpr uint32_t INPUT_CONTROL_NEXT_MOUSE = 1U << 3U;
constexpr uint32_t MOUSE_BUTTON_LEFT = 1U;
constexpr uint32_t MOUSE_BUTTON_RIGHT = 1U << 1U;
constexpr uint32_t MOUSE_BUTTON_MIDDLE = 1U << 2U;
constexpr uint32_t MOUSE_BUTTON_X1 = 1U << 3U;
constexpr uint32_t MOUSE_BUTTON_X2 = 1U << 4U;
constexpr uint32_t BLITTER_BASE = 0x10005000U;
constexpr uint32_t BLITTER_SOURCE = BLITTER_BASE;
constexpr uint32_t BLITTER_DESTINATION = BLITTER_BASE + 4U;
constexpr uint32_t BLITTER_SOURCE_STRIDE = BLITTER_BASE + 8U;
constexpr uint32_t BLITTER_DESTINATION_STRIDE = BLITTER_BASE + 12U;
constexpr uint32_t BLITTER_WIDTH = BLITTER_BASE + 16U;
constexpr uint32_t BLITTER_HEIGHT = BLITTER_BASE + 20U;
constexpr uint32_t BLITTER_COLOR = BLITTER_BASE + 24U;
constexpr uint32_t BLITTER_TRANSPARENT_COLOR = BLITTER_BASE + 28U;
constexpr uint32_t BLITTER_COMMAND = BLITTER_BASE + 32U;
constexpr uint32_t BLITTER_STATUS = BLITTER_BASE + 36U;
constexpr uint32_t BLITTER_TRANSFORM_SOURCE = BLITTER_BASE + 40U;
constexpr uint32_t BLITTER_TRANSFORM_STRIDE = BLITTER_BASE + 44U;
constexpr uint32_t BLITTER_END = BLITTER_BASE + 48U;
constexpr uint32_t BLITTER_COMMAND_FILL = 1U;
constexpr uint32_t BLITTER_COMMAND_COPY = 2U;
constexpr uint32_t BLITTER_COMMAND_COPY_TRANSPARENT = 3U;
constexpr uint32_t BLITTER_COMMAND_COPY_TRANSFORM = 4U;
constexpr uint32_t BLITTER_STATUS_BUSY = 1U;
constexpr uint32_t STORAGE_BASE = 0x10006000U;
constexpr uint32_t STORAGE_SECTOR_LOW = STORAGE_BASE;
constexpr uint32_t STORAGE_SECTOR_HIGH = STORAGE_BASE + 4U;
constexpr uint32_t STORAGE_DESTINATION = STORAGE_BASE + 8U;
constexpr uint32_t STORAGE_COUNT = STORAGE_BASE + 12U;
constexpr uint32_t STORAGE_COMMAND = STORAGE_BASE + 16U;
constexpr uint32_t STORAGE_STATUS = STORAGE_BASE + 20U;
constexpr uint32_t STORAGE_SECTOR_SIZE_REGISTER = STORAGE_BASE + 24U;
constexpr uint32_t STORAGE_SECTOR_COUNT_LOW = STORAGE_BASE + 28U;
constexpr uint32_t STORAGE_SECTOR_COUNT_HIGH = STORAGE_BASE + 32U;
constexpr uint32_t STORAGE_ERROR = STORAGE_BASE + 36U;
constexpr uint32_t STORAGE_INTERRUPT_ENABLE = STORAGE_BASE + 40U;
constexpr uint32_t STORAGE_INTERRUPT_STATUS = STORAGE_BASE + 44U;
constexpr uint32_t STORAGE_PIO_DATA = STORAGE_BASE + 48U;
constexpr uint32_t STORAGE_PIO_REMAINING = STORAGE_BASE + 52U;
constexpr uint32_t STORAGE_END = STORAGE_BASE + 56U;
constexpr uint32_t STORAGE_SECTOR_SIZE = 512U;
constexpr uint32_t STORAGE_COMMAND_READ = 1U;
constexpr uint32_t STORAGE_COMMAND_READ_PIO = 2U;
constexpr uint32_t STORAGE_COMMAND_WRITE = 3U;
constexpr uint32_t STORAGE_STATUS_PRESENT = 1U;
constexpr uint32_t STORAGE_STATUS_BUSY = 1U << 1U;
constexpr uint32_t STORAGE_STATUS_ERROR = 1U << 2U;
constexpr uint32_t STORAGE_STATUS_DATA_READY = 1U << 3U;
constexpr uint32_t STORAGE_INTERRUPT_COMPLETION = 1U;
constexpr uint32_t STORAGE_ERROR_NONE = 0U;
constexpr uint32_t STORAGE_ERROR_NO_MEDIA = 1U;
constexpr uint32_t STORAGE_ERROR_BUSY = 2U;
constexpr uint32_t STORAGE_ERROR_INVALID_COMMAND = 3U;
constexpr uint32_t STORAGE_ERROR_INVALID_BUFFER = 4U;
constexpr uint32_t STORAGE_ERROR_OUT_OF_RANGE = 5U;
constexpr uint32_t STORAGE_ERROR_DATA_UNAVAILABLE = 6U;
constexpr uint32_t AUDIO_BASE = 0x10007000U;
constexpr uint32_t AUDIO_SOURCE = AUDIO_BASE;
constexpr uint32_t AUDIO_LENGTH = AUDIO_BASE + 4U;
constexpr uint32_t AUDIO_RATE = AUDIO_BASE + 8U;
constexpr uint32_t AUDIO_VOICE = AUDIO_BASE + 12U;
constexpr uint32_t AUDIO_VOLUME = AUDIO_BASE + 16U;
constexpr uint32_t AUDIO_CONTROL = AUDIO_BASE + 20U;
constexpr uint32_t AUDIO_STATUS = AUDIO_BASE + 24U;
constexpr uint32_t AUDIO_END = AUDIO_BASE + 28U;
constexpr uint32_t AUDIO_VOICE_COUNT = 2;
constexpr uint32_t AUDIO_MAX_BYTES = 8U * 1024U * 1024U;
constexpr uint32_t AUDIO_STOP = 1U;
constexpr uint32_t AUDIO_PLAY = 2U;
constexpr uint32_t AUDIO_LOOP = 3U;
constexpr uint32_t AUDIO_PRESENT = 1U;
constexpr uint32_t AUDIO_BUSY = 2U;
constexpr uint32_t RAM_BASE = 0x80000000U;
constexpr std::size_t DEFAULT_RAM_SIZE = 128U * 1024U * 1024U;
constexpr uint32_t DEFAULT_STACK_SIZE = 1U * 1024U * 1024U;
constexpr uint32_t STACK_GUARD_SIZE = 4U * 1024U;
constexpr uint32_t DEFAULT_STACK_TOP = RAM_BASE + static_cast<uint32_t>(DEFAULT_RAM_SIZE);
constexpr uint32_t DEFAULT_STACK_BOTTOM = DEFAULT_STACK_TOP - DEFAULT_STACK_SIZE;
constexpr uint32_t STACK_GUARD_BASE = DEFAULT_STACK_BOTTOM - STACK_GUARD_SIZE;
constexpr uint8_t STACK_FILL_BYTE = 0xa5U;
constexpr uint8_t STACK_GUARD_BYTE = 0xd3U;

enum class StopReason
{
    none,
    ecall,
    ebreak,
    fault
};

enum class InstructionKind : std::size_t
{
    LUI,
    AUIPC,
    JAL,
    JALR,
    BEQ,
    BNE,
    BLT,
    BGE,
    BLTU,
    BGEU,
    LB,
    LH,
    LW,
    LBU,
    LHU,
    SB,
    SH,
    SW,
    ADDI,
    SLTI,
    SLTIU,
    XORI,
    ORI,
    ANDI,
    SLLI,
    SRLI,
    SRAI,
    ADD,
    SUB,
    SLL,
    SLT,
    SLTU,
    XOR,
    SRL,
    SRA,
    OR,
    AND,
    FENCE,
    ECALL,
    EBREAK,
    CSRRW,
    CSRRS,
    CSRRC,
    CSRRWI,
    CSRRSI,
    CSRRCI,
    MRET,
    WFI,
    MUL,
    MULH,
    MULHSU,
    MULHU,
    DIV,
    DIVU,
    REM,
    REMU,
    ILLEGAL,
    COUNT
};

constexpr std::size_t INSTRUCTION_KIND_COUNT = static_cast<std::size_t>(InstructionKind::COUNT);

const char* instructionKindName(InstructionKind kind);

struct Statistics
{
    uint64_t cycles = 0;
    uint64_t instructions = 0;
    uint64_t instructionFetches = 0;
    uint64_t loads = 0;
    uint64_t stores = 0;
    uint64_t mmioReads = 0;
    uint64_t mmioWrites = 0;
    uint64_t framebufferReads = 0;
    uint64_t framebufferWrites = 0;
    uint64_t framebufferReadBytes = 0;
    uint64_t framebufferWrittenBytes = 0;
    std::array<uint64_t, AUDIO_VOICE_COUNT> audioSamplesSubmitted{};
    uint64_t framesPresented = 0;
    std::vector<uint64_t> frameInstructions;
    std::vector<uint64_t> frameCycles;
    uint64_t blitterCommands = 0;
    uint64_t blitterFillCommands = 0;
    uint64_t blitterCopyCommands = 0;
    uint64_t blitterTransparentCopyCommands = 0;
    uint64_t blitterTransformCopyCommands = 0;
    uint64_t blitterPixelsRequested = 0;
    uint64_t blitterPixelsWritten = 0;
    uint64_t blitterPixelsSkipped = 0;
    uint64_t blitterBytesRead = 0;
    uint64_t blitterBytesWritten = 0;
    uint64_t blitterCyclesBusy = 0;
    uint64_t storageReadCommands = 0;
    uint64_t storageDmaReadCommands = 0;
    uint64_t storagePioReadCommands = 0;
    uint64_t storageWriteCommands = 0;
    uint64_t storageCompletedCommands = 0;
    uint64_t storageSectorsRead = 0;
    uint64_t storageBytesRead = 0;
    uint64_t storageSectorsWritten = 0;
    uint64_t storageBytesWritten = 0;
    uint64_t storageCyclesBusy = 0;
    uint64_t storageErrors = 0;
    uint64_t machineTimerInterrupts = 0;
    uint64_t machineExternalInterrupts = 0;
    uint64_t idleCycles = 0;
    uint64_t keyboardEvents = 0;
    uint64_t keyboardEventsDropped = 0;
    uint64_t mouseEvents = 0;
    uint64_t branches = 0;
    uint64_t branchesTaken = 0;
    std::array<uint64_t, INSTRUCTION_KIND_COUNT> instructionCounts{};
};

class Machine
{
  public:
    explicit Machine(std::size_t ramSize = DEFAULT_RAM_SIZE, bool enableMExtension = false, uint64_t clockHz = 0);

    void reset(uint32_t entryPoint = ROM_BASE);
    bool step();

    bool loadImage(uint32_t address, const uint8_t* data, std::size_t size);
    bool loadImage(uint32_t address, const std::vector<uint8_t>& data);
    bool zeroImage(uint32_t address, std::size_t size);
    void mountStorageImage(std::vector<uint8_t> image);

    void setUartOutput(std::function<void(uint8_t)> output);
    using AudioOutput = std::function<void(uint32_t, const uint8_t*, uint32_t, uint32_t, uint32_t, bool)>;
    void setAudioOutput(AudioOutput output);
    void pushKeyEvent(uint16_t code, bool pressed, bool repeated = false);
    void setMouseState(uint32_t x, uint32_t y, uint32_t buttons);
    void addMouseWheel(int32_t steps);

    uint32_t programCounter() const;
    uint32_t lastInstructionAddress() const;
    void setProgramCounter(uint32_t value);
    uint32_t registerValue(std::size_t index) const;
    void setRegister(std::size_t index, uint32_t value);
    uint32_t debugRead32(uint32_t address) const;

    const Statistics& statistics() const;
    const std::vector<uint8_t>& framebuffer() const;
    uint32_t paletteColor(std::size_t index) const;
    uint64_t storageSectorCount() const;
    const std::vector<uint8_t>& storageImage() const;
    bool storageDirty() const;
    bool stackDiagnosticsAvailable() const;
    bool stackTrackingActive() const;
    uint64_t stackHighWaterBytes() const;
    bool stackGuardIntact() const;
    StopReason stopReason() const;
    const std::string& error() const;
    bool mExtensionEnabled() const;

  private:
    struct MouseEvent
    {
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t buttons = 0;
        uint32_t sequence = 0;
        bool coalescible = false;
    };

    bool readMemory(uint32_t address, unsigned width, uint32_t& value, bool instructionFetch);
    bool writeMemory(uint32_t address, unsigned width, uint32_t value);
    bool readMapped(uint32_t address, unsigned width, uint32_t& value) const;
    bool writeRegister(uint32_t index, uint32_t value);
    bool fail(const std::string& message);
    bool executeMExtension(uint32_t instruction, uint32_t rd, uint32_t rs1, uint32_t rs2);
    bool readCsr(uint32_t address, uint32_t& value);
    bool writeCsr(uint32_t address, uint32_t value);
    bool timerInterruptPending() const;
    bool storageExternalInterruptPending() const;
    void enterMachineInterrupt(uint32_t cause);
    void advanceIdleCycles(uint64_t cycles);
    void tickDevices();
    bool startBlitter(uint32_t command);
    bool validBlitterRectangle(uint32_t address, uint32_t stride, uint32_t width, uint32_t height, bool writable) const;
    uint8_t readBlitterByte(uint32_t address);
    void writeBlitterByte(uint32_t address, uint8_t value);
    void tickBlitter();
    void advanceBlitterPixel();
    bool startStorage(uint32_t command);
    void setStorageError(uint32_t error);
    void tickStorage();
    void completeStorage();
    bool writeAudio(uint32_t address, uint32_t value);
    uint64_t audioTimeMicroseconds() const;
    void initializeStackDiagnostics();
    bool observeStackPointer();
    uint64_t virtualMicroseconds() const;
    void enqueueMouseEvent(bool coalescible);

    std::array<uint32_t, 32> _registers{};
    uint32_t _pc = ROM_BASE;
    uint32_t _lastInstructionAddress = ROM_BASE;
    std::array<uint8_t, ROM_SIZE> _rom{};
    std::vector<uint8_t> _ram;
    std::array<uint8_t, PALETTE_SIZE> _palette{};
    std::vector<uint8_t> _framebuffer;
    std::array<uint32_t, KEYBOARD_QUEUE_CAPACITY> _keyboardQueue{};
    std::size_t _keyboardQueueHead = 0;
    std::size_t _keyboardQueueSize = 0;
    bool _keyboardQueueOverflow = false;
    std::array<MouseEvent, MOUSE_QUEUE_CAPACITY> _mouseQueue{};
    std::size_t _mouseQueueHead = 0;
    std::size_t _mouseQueueSize = 0;
    uint32_t _mouseX = 0;
    uint32_t _mouseY = 0;
    uint32_t _mouseButtons = 0;
    uint32_t _mouseWheel = 0;
    uint32_t _mouseSequence = 0;
    std::function<void(uint8_t)> _uartOutput;
    AudioOutput _audioOutput;
    uint32_t _audioSource = 0;
    uint32_t _audioLength = 0;
    uint32_t _audioRate = 0;
    uint32_t _audioVoice = 0;
    uint32_t _audioVolume = 100;
    std::array<uint64_t, AUDIO_VOICE_COUNT> _audioEndUs{};
    Statistics _statistics;
    StopReason _stopReason = StopReason::none;
    std::string _error;
    bool _enableMExtension = false;
    uint64_t _clockHz = 0;
    uint64_t _timerCompare = std::numeric_limits<uint64_t>::max();
    uint32_t _mstatus = 0;
    uint32_t _mie = 0;
    uint32_t _mtvec = 0;
    uint32_t _mscratch = 0;
    uint32_t _mepc = 0;
    uint32_t _mcause = 0;
    uint32_t _mtval = 0;
    uint64_t _lastFrameInstruction = 0;
    uint64_t _lastFrameCycle = 0;
    bool _framePresentationPending = false;
    uint32_t _blitterSource = 0;
    uint32_t _blitterDestination = 0;
    uint32_t _blitterSourceStride = 0;
    uint32_t _blitterDestinationStride = 0;
    uint32_t _blitterWidth = 0;
    uint32_t _blitterHeight = 0;
    uint8_t _blitterColor = 0;
    uint8_t _blitterTransparentColor = 0;
    uint32_t _blitterTransformSource = 0;
    uint32_t _blitterTransformStride = 0;
    uint32_t _blitterActiveCommand = 0;
    uint32_t _blitterX = 0;
    uint32_t _blitterY = 0;
    uint8_t _blitterSourceLatch = 0;
    uint8_t _blitterPhase = 0;
    bool _blitterBusy = false;
    std::vector<uint8_t> _storageImage;
    uint64_t _storageSector = 0;
    uint32_t _storageDestination = 0;
    uint32_t _storageCount = 0;
    uint32_t _storageActiveCommand = 0;
    uint32_t _storageError = STORAGE_ERROR_NONE;
    uint64_t _storageTransferOffset = 0;
    bool _storageBusy = false;
    bool _storageInterruptEnabled = false;
    bool _storageInterruptPending = false;
    uint8_t _storagePioData = 0;
    bool _storagePioDataReady = false;
    bool _storageDirty = false;
    bool _stackDiagnosticsAvailable = false;
    bool _stackTrackingActive = false;
    bool _stackGuardViolated = false;
    uint32_t _minimumStackPointer = DEFAULT_STACK_TOP;
};
} // namespace riscv32
