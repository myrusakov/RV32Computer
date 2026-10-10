#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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
constexpr uint32_t TIMER_END = TIMER_BASE + 24U;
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
constexpr uint32_t KEYBOARD_STATUS_COUNT_MASK = 0xffU;
constexpr uint32_t KEYBOARD_STATUS_OVERFLOW = 1U << 31U;
constexpr uint32_t KEY_EVENT_CODE_MASK = 0xffffU;
constexpr uint32_t KEY_EVENT_PRESSED = 1U << 16U;
constexpr uint32_t KEY_EVENT_REPEAT = 1U << 17U;
constexpr uint32_t INPUT_CONTROL_CLEAR_KEYBOARD = 1U;
constexpr uint32_t INPUT_CONTROL_CLEAR_OVERFLOW = 1U << 1U;
constexpr uint32_t INPUT_CONTROL_CLEAR_WHEEL = 1U << 2U;
constexpr uint32_t MOUSE_BUTTON_LEFT = 1U;
constexpr uint32_t MOUSE_BUTTON_RIGHT = 1U << 1U;
constexpr uint32_t MOUSE_BUTTON_MIDDLE = 1U << 2U;
constexpr uint32_t MOUSE_BUTTON_X1 = 1U << 3U;
constexpr uint32_t MOUSE_BUTTON_X2 = 1U << 4U;
constexpr uint32_t RAM_BASE = 0x80000000U;
constexpr std::size_t DEFAULT_RAM_SIZE = 128U * 1024U * 1024U;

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
    uint64_t framesPresented = 0;
    std::vector<uint64_t> frameInstructions;
    std::vector<uint64_t> frameCycles;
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

    void setUartOutput(std::function<void(uint8_t)> output);
    void pushKeyEvent(uint16_t code, bool pressed, bool repeated = false);
    void setMouseState(uint32_t x, uint32_t y, uint32_t buttons);
    void addMouseWheel(int32_t steps);

    uint32_t programCounter() const;
    void setProgramCounter(uint32_t value);
    uint32_t registerValue(std::size_t index) const;
    void setRegister(std::size_t index, uint32_t value);
    uint32_t debugRead32(uint32_t address) const;

    const Statistics& statistics() const;
    const std::vector<uint8_t>& framebuffer() const;
    uint32_t paletteColor(std::size_t index) const;
    StopReason stopReason() const;
    const std::string& error() const;
    bool mExtensionEnabled() const;

  private:
    bool readMemory(uint32_t address, unsigned width, uint32_t& value, bool instructionFetch);
    bool writeMemory(uint32_t address, unsigned width, uint32_t value);
    bool readMapped(uint32_t address, unsigned width, uint32_t& value) const;
    bool writeRegister(uint32_t index, uint32_t value);
    bool fail(const std::string& message);
    bool executeMExtension(uint32_t instruction, uint32_t rd, uint32_t rs1, uint32_t rs2);
    uint64_t virtualMicroseconds() const;

    std::array<uint32_t, 32> _registers{};
    uint32_t _pc = ROM_BASE;
    std::array<uint8_t, ROM_SIZE> _rom{};
    std::vector<uint8_t> _ram;
    std::array<uint8_t, PALETTE_SIZE> _palette{};
    std::vector<uint8_t> _framebuffer;
    std::array<uint32_t, KEYBOARD_QUEUE_CAPACITY> _keyboardQueue{};
    std::size_t _keyboardQueueHead = 0;
    std::size_t _keyboardQueueSize = 0;
    bool _keyboardQueueOverflow = false;
    uint32_t _mouseX = 0;
    uint32_t _mouseY = 0;
    uint32_t _mouseButtons = 0;
    uint32_t _mouseWheel = 0;
    uint32_t _mouseSequence = 0;
    std::function<void(uint8_t)> _uartOutput;
    Statistics _statistics;
    StopReason _stopReason = StopReason::none;
    std::string _error;
    bool _enableMExtension = false;
    uint64_t _clockHz = 0;
    uint64_t _lastFrameInstruction = 0;
    uint64_t _lastFrameCycle = 0;
    bool _framePresentationPending = false;
};
} // namespace riscv32
