#include "riscv32/elf_loader.h"
#include "riscv32/function_profiler.h"
#include "riscv32/machine.h"

#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(expression)                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expression))                                                                                             \
        {                                                                                                              \
            std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expression << '\n';                        \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

void append32(std::vector<uint8_t>& bytes, const uint32_t value)
{
    bytes.push_back(static_cast<uint8_t>(value));
    bytes.push_back(static_cast<uint8_t>(value >> 8U));
    bytes.push_back(static_cast<uint8_t>(value >> 16U));
    bytes.push_back(static_cast<uint8_t>(value >> 24U));
}

void put16(std::vector<uint8_t>& bytes, const std::size_t offset, const uint16_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1U] = static_cast<uint8_t>(value >> 8U);
}

void put32(std::vector<uint8_t>& bytes, const std::size_t offset, const uint32_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1U] = static_cast<uint8_t>(value >> 8U);
    bytes[offset + 2U] = static_cast<uint8_t>(value >> 16U);
    bytes[offset + 3U] = static_cast<uint8_t>(value >> 24U);
}

std::vector<uint8_t> words(const std::initializer_list<uint32_t> instructions)
{
    std::vector<uint8_t> bytes;
    for (const uint32_t instruction : instructions)
    {
        append32(bytes, instruction);
    }
    return bytes;
}

uint32_t encodeI(const int32_t immediate, const uint32_t rs1, const uint32_t funct3, const uint32_t rd,
                 const uint32_t opcode = 0x13U)
{
    return (static_cast<uint32_t>(immediate) & 0xfffU) << 20U | rs1 << 15U | funct3 << 12U | rd << 7U | opcode;
}

uint32_t encodeR(const uint32_t funct7, const uint32_t rs2, const uint32_t rs1, const uint32_t funct3,
                 const uint32_t rd)
{
    return funct7 << 25U | rs2 << 20U | rs1 << 15U | funct3 << 12U | rd << 7U | 0x33U;
}

uint32_t encodeS(const int32_t immediate, const uint32_t rs2, const uint32_t rs1, const uint32_t funct3)
{
    const uint32_t imm = static_cast<uint32_t>(immediate) & 0xfffU;
    return (imm >> 5U) << 25U | rs2 << 20U | rs1 << 15U | funct3 << 12U | (imm & 0x1fU) << 7U | 0x23U;
}

uint32_t encodeCsr(const uint32_t csr, const uint32_t source, const uint32_t funct3, const uint32_t rd)
{
    return csr << 20U | source << 15U | funct3 << 12U | rd << 7U | 0x73U;
}

uint32_t encodeB(const int32_t immediate, const uint32_t rs2, const uint32_t rs1, const uint32_t funct3)
{
    const uint32_t imm = static_cast<uint32_t>(immediate) & 0x1fffU;
    return ((imm >> 12U) & 1U) << 31U | ((imm >> 5U) & 0x3fU) << 25U | rs2 << 20U | rs1 << 15U | funct3 << 12U |
           ((imm >> 1U) & 0xfU) << 8U | ((imm >> 11U) & 1U) << 7U | 0x63U;
}

void loadAndReset(riscv32::Machine& machine, const std::vector<uint8_t>& code)
{
    CHECK(machine.loadImage(0, code));
    machine.reset(0);
}

uint64_t instructionCount(const riscv32::Machine& machine, const riscv32::InstructionKind kind)
{
    return machine.statistics().instructionCounts[static_cast<std::size_t>(kind)];
}

void testUpperAndImmediateInstructions()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine,
                 words({0x123451b7U, // lui x3, 0x12345
                        0x00001217U, // auipc x4, 1
                        encodeI(-1, 0, 0, 5), encodeI(-2, 5, 2, 6), encodeI(-1, 5, 3, 7), encodeI(0x55, 5, 4, 8),
                        encodeI(0x55, 0, 6, 9), encodeI(0x0f, 8, 7, 10), encodeI(4, 9, 1, 11), encodeI(1, 5, 5, 12),
                        encodeI(0x401, 5, 5, 13)}));
    for (int i = 0; i < 11; ++i)
    {
        CHECK(machine.step());
    }
    CHECK(machine.registerValue(3) == 0x12345000U);
    CHECK(machine.registerValue(4) == 0x00001004U);
    CHECK(machine.registerValue(5) == 0xffffffffU);
    CHECK(machine.registerValue(6) == 0U);
    CHECK(machine.registerValue(7) == 0U);
    CHECK(machine.registerValue(8) == 0xffffffaaU);
    CHECK(machine.registerValue(9) == 0x55U);
    CHECK(machine.registerValue(10) == 0x0aU);
    CHECK(machine.registerValue(11) == 0x550U);
    CHECK(machine.registerValue(12) == 0x7fffffffU);
    CHECK(machine.registerValue(13) == 0xffffffffU);
    CHECK(machine.registerValue(0) == 0U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LUI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::AUIPC) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ADDI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLTI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLTIU) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::XORI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ORI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ANDI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLLI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SRLI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SRAI) == 1U);
}

void testRegisterInstructions()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine,
                 words({encodeR(0, 2, 1, 0, 3), encodeR(0x20, 2, 1, 0, 4), encodeR(0, 2, 1, 1, 5),
                        encodeR(0, 2, 1, 2, 6), encodeR(0, 2, 1, 3, 7), encodeR(0, 2, 1, 4, 8), encodeR(0, 2, 1, 5, 9),
                        encodeR(0x20, 2, 1, 5, 10), encodeR(0, 2, 1, 6, 11), encodeR(0, 2, 1, 7, 12)}));
    machine.setRegister(1, 0xfffffff0U);
    machine.setRegister(2, 4U);
    for (int i = 0; i < 10; ++i)
    {
        CHECK(machine.step());
    }
    CHECK(machine.registerValue(3) == 0xfffffff4U);
    CHECK(machine.registerValue(4) == 0xffffffecU);
    CHECK(machine.registerValue(5) == 0xffffff00U);
    CHECK(machine.registerValue(6) == 1U);
    CHECK(machine.registerValue(7) == 0U);
    CHECK(machine.registerValue(8) == 0xfffffff4U);
    CHECK(machine.registerValue(9) == 0x0fffffffU);
    CHECK(machine.registerValue(10) == 0xffffffffU);
    CHECK(machine.registerValue(11) == 0xfffffff4U);
    CHECK(machine.registerValue(12) == 0U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ADD) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SUB) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLL) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLT) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SLTU) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::XOR) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SRL) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SRA) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::OR) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::AND) == 1U);
}

void testLoadsStoresAndBranches()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeS(0, 2, 1, 2), encodeI(0, 1, 0, 3, 0x03), encodeI(0, 1, 4, 4, 0x03),
                                 encodeI(0, 1, 1, 5, 0x03), encodeI(0, 1, 5, 6, 0x03), encodeI(0, 1, 2, 7, 0x03),
                                 encodeB(8, 2, 2, 0), encodeI(1, 0, 0, 8), encodeI(2, 0, 0, 8)}));
    machine.setRegister(1, riscv32::RAM_BASE);
    machine.setRegister(2, 0x8000ff80U);
    for (int i = 0; i < 7; ++i)
    {
        CHECK(machine.step());
    }
    CHECK(machine.programCounter() == 32U);
    CHECK(machine.step());
    CHECK(machine.registerValue(3) == 0xffffff80U);
    CHECK(machine.registerValue(4) == 0x80U);
    CHECK(machine.registerValue(5) == 0xffffff80U);
    CHECK(machine.registerValue(6) == 0x0000ff80U);
    CHECK(machine.registerValue(7) == 0x8000ff80U);
    CHECK(machine.registerValue(8) == 2U);
    CHECK(machine.debugRead32(riscv32::RAM_BASE) == 0x8000ff80U);
    CHECK(machine.statistics().loads == 5U);
    CHECK(machine.statistics().stores == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LB) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LBU) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LH) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LHU) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::LW) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SW) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::BEQ) == 1U);
}

void testAllBranchConditions()
{
    struct BranchCase
    {
        uint32_t funct3;
        uint32_t lhs;
        uint32_t rhs;
        uint32_t expectedPc;
        riscv32::InstructionKind kind;
    };
    const BranchCase cases[] = {
        {0, 7, 7, 8U, riscv32::InstructionKind::BEQ},           {0, 7, 8, 4U, riscv32::InstructionKind::BEQ},
        {1, 7, 8, 8U, riscv32::InstructionKind::BNE},           {1, 7, 7, 4U, riscv32::InstructionKind::BNE},
        {4, 0xffffffffU, 1, 8U, riscv32::InstructionKind::BLT}, {4, 1, 0xffffffffU, 4U, riscv32::InstructionKind::BLT},
        {5, 1, 0xffffffffU, 8U, riscv32::InstructionKind::BGE}, {5, 0xffffffffU, 1, 4U, riscv32::InstructionKind::BGE},
        {6, 1, 2, 8U, riscv32::InstructionKind::BLTU},          {6, 2, 1, 4U, riscv32::InstructionKind::BLTU},
        {7, 2, 1, 8U, riscv32::InstructionKind::BGEU},          {7, 1, 2, 4U, riscv32::InstructionKind::BGEU},
    };

    riscv32::Machine machine(4096);
    for (const BranchCase& branchCase : cases)
    {
        loadAndReset(machine, words({encodeB(8, 2, 1, branchCase.funct3)}));
        machine.setRegister(1, branchCase.lhs);
        machine.setRegister(2, branchCase.rhs);
        CHECK(machine.step());
        CHECK(machine.programCounter() == branchCase.expectedPc);
        CHECK(instructionCount(machine, branchCase.kind) == 1U);
        CHECK(machine.statistics().branches == 1U);
        CHECK(machine.statistics().branchesTaken == (branchCase.expectedPc == 8U ? 1U : 0U));
    }
}

void testStoreWidthsAndSystemInstructions()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeS(0, 2, 1, 0), encodeS(2, 2, 1, 1), 0x0000000fU, 0x00000073U}));
    machine.setRegister(1, riscv32::RAM_BASE);
    machine.setRegister(2, 0xaabbccddU);
    CHECK(machine.step());
    CHECK(machine.step());
    CHECK(machine.step());
    CHECK(machine.debugRead32(riscv32::RAM_BASE) == 0xccdd00ddU);
    CHECK(!machine.step());
    CHECK(machine.stopReason() == riscv32::StopReason::ecall);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SB) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::SH) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::FENCE) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ECALL) == 1U);
}

void testJumpsAndStops()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({0x008000efU, encodeI(99, 0, 0, 2), encodeI(16, 0, 0, 3), encodeI(0, 3, 0, 4, 0x67),
                                 0x00100073U}));
    CHECK(machine.step());
    CHECK(machine.programCounter() == 8U);
    CHECK(machine.registerValue(1) == 4U);
    CHECK(machine.step());
    CHECK(machine.step());
    CHECK(machine.programCounter() == 16U);
    CHECK(machine.registerValue(4) == 16U);
    CHECK(!machine.step());
    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(instructionCount(machine, riscv32::InstructionKind::JAL) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::JALR) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::EBREAK) == 1U);
}

void testMExtension()
{
    const uint32_t mul = encodeR(1, 2, 1, 0, 3);
    riscv32::Machine withoutM(4096, false);
    loadAndReset(withoutM, words({mul}));
    CHECK(!withoutM.step());
    CHECK(withoutM.stopReason() == riscv32::StopReason::fault);

    riscv32::Machine withM(4096, true);
    loadAndReset(withM, words({mul, encodeR(1, 2, 1, 1, 4), encodeR(1, 2, 1, 2, 5), encodeR(1, 2, 1, 3, 6),
                               encodeR(1, 2, 1, 4, 7), encodeR(1, 2, 1, 5, 8), encodeR(1, 2, 1, 6, 9),
                               encodeR(1, 2, 1, 7, 10)}));
    withM.setRegister(1, static_cast<uint32_t>(-20));
    withM.setRegister(2, 6);
    for (int i = 0; i < 8; ++i)
    {
        CHECK(withM.step());
    }
    CHECK(withM.registerValue(3) == static_cast<uint32_t>(-120));
    CHECK(withM.registerValue(4) == 0xffffffffU);
    CHECK(withM.registerValue(5) == 0xffffffffU);
    CHECK(withM.registerValue(6) == 5U);
    CHECK(withM.registerValue(7) == static_cast<uint32_t>(-3));
    CHECK(withM.registerValue(8) == 715827879U);
    CHECK(withM.registerValue(9) == static_cast<uint32_t>(-2));
    CHECK(withM.registerValue(10) == 2U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::MUL) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::MULH) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::MULHSU) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::MULHU) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::DIV) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::DIVU) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::REM) == 1U);
    CHECK(instructionCount(withM, riscv32::InstructionKind::REMU) == 1U);
}

void testInstructionStatistics()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeI(1, 0, 0, 1), encodeB(8, 0, 1, 0), encodeB(8, 0, 1, 1), encodeI(99, 0, 0, 2),
                                 0x00100073U}));

    CHECK(machine.step());
    CHECK(machine.step());
    CHECK(machine.step());
    CHECK(machine.programCounter() == 16U);
    CHECK(!machine.step());

    const riscv32::Statistics& stats = machine.statistics();
    CHECK(stats.instructions == 4U);
    CHECK(stats.branches == 2U);
    CHECK(stats.branchesTaken == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::ADDI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::BEQ) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::BNE) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::EBREAK) == 1U);

    uint64_t instructionCountSum = 0;
    for (const uint64_t count : stats.instructionCounts)
    {
        instructionCountSum += count;
    }
    CHECK(instructionCountSum == stats.instructions);
    CHECK(std::string(riscv32::instructionKindName(riscv32::InstructionKind::BNE)) == "BNE");
}

void testCsrInstructions()
{
    constexpr uint32_t csrMscratch = 0x340U;
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeCsr(csrMscratch, 1, 1, 3), encodeCsr(csrMscratch, 2, 2, 4),
                                 encodeCsr(csrMscratch, 1, 3, 5), encodeCsr(csrMscratch, 5, 5, 6),
                                 encodeCsr(csrMscratch, 2, 6, 7), encodeCsr(csrMscratch, 1, 7, 8),
                                 encodeCsr(csrMscratch, 0, 2, 9)}));
    machine.setRegister(1, 0x0fU);
    machine.setRegister(2, 0x30U);

    for (int i = 0; i < 7; ++i)
    {
        CHECK(machine.step());
    }

    CHECK(machine.registerValue(3) == 0U);
    CHECK(machine.registerValue(4) == 0x0fU);
    CHECK(machine.registerValue(5) == 0x3fU);
    CHECK(machine.registerValue(6) == 0x30U);
    CHECK(machine.registerValue(7) == 5U);
    CHECK(machine.registerValue(8) == 7U);
    CHECK(machine.registerValue(9) == 6U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRW) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRS) == 2U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRC) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRWI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRSI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::CSRRCI) == 1U);
}

void testTimer()
{
    riscv32::Machine machine(4096, false, 1000000U);
    loadAndReset(machine, words({encodeI(0, 1, 2, 3, 0x03), encodeI(0, 1, 2, 4, 0x03), encodeI(8, 1, 2, 5, 0x03),
                                 encodeI(16, 1, 2, 6, 0x03), encodeI(20, 1, 2, 7, 0x03)}));
    machine.setRegister(1, riscv32::TIMER_BASE);

    CHECK(machine.step());
    CHECK(machine.registerValue(3) == 0U);
    CHECK(machine.step());
    CHECK(machine.registerValue(4) == 1U);
    CHECK(machine.step());
    CHECK(machine.registerValue(5) == 2U);
    CHECK(machine.step());
    CHECK(machine.registerValue(6) == 1000000U);
    CHECK(machine.step());
    CHECK(machine.registerValue(7) == 0U);
    CHECK(machine.statistics().loads == 5U);
    CHECK(machine.statistics().mmioReads == 5U);

    riscv32::Machine readOnlyTimer(4096, false, 1000000U);
    loadAndReset(readOnlyTimer, words({encodeS(0, 2, 1, 2)}));
    readOnlyTimer.setRegister(1, riscv32::TIMER_BASE);
    readOnlyTimer.setRegister(2, 0x12345678U);
    CHECK(!readOnlyTimer.step());
    CHECK(readOnlyTimer.error().find("read-only timer") != std::string::npos);
}

void testTimerInterrupt()
{
    constexpr uint32_t csrMstatus = 0x300U;
    constexpr uint32_t csrMie = 0x304U;
    constexpr uint32_t csrMtvec = 0x305U;
    constexpr uint32_t csrMcause = 0x342U;
    constexpr uint32_t machineInterruptEnable = 1U << 3U;
    constexpr uint32_t machineTimerInterruptEnable = 1U << 7U;
    constexpr uint32_t handlerAddress = 0x20U;
    constexpr uint32_t timerInterruptCause = 0x80000007U;

    riscv32::Machine machine(4096);
    loadAndReset(machine,
                 words({encodeS(24, 5, 6, 2), encodeS(28, 7, 6, 2), encodeCsr(csrMtvec, 4, 1, 0),
                        encodeCsr(csrMie, 1, 2, 0), encodeCsr(csrMstatus, 2, 2, 0), 0x10500073U, 0x00100073U,
                        encodeI(0, 0, 0, 0), encodeCsr(csrMcause, 0, 2, 3), encodeCsr(csrMie, 0, 1, 0), 0x30200073U}));
    machine.setRegister(1, machineTimerInterruptEnable);
    machine.setRegister(2, machineInterruptEnable);
    machine.setRegister(4, handlerAddress);
    machine.setRegister(5, 20U);
    machine.setRegister(6, riscv32::TIMER_BASE);
    machine.setRegister(7, 0U);

    for (int i = 0; i < 9; ++i)
    {
        CHECK(machine.step());
    }
    CHECK(!machine.step());

    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.registerValue(3) == timerInterruptCause);
    CHECK(machine.statistics().machineTimerInterrupts == 1U);
    CHECK(machine.statistics().idleCycles == 14U);
    CHECK(machine.statistics().instructions == 10U);
    CHECK(machine.statistics().cycles == 24U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::WFI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::MRET) == 1U);
}

void testDisplay()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeI(0, 1, 2, 3, 0x03), encodeI(4, 1, 2, 4, 0x03), encodeI(8, 1, 2, 7, 0x03),
                                 encodeI(12, 1, 2, 8, 0x03), encodeI(16, 1, 2, 9, 0x03), encodeI(20, 1, 2, 10, 0x03),
                                 encodeS(0, 2, 5, 2), encodeS(0, 2, 6, 0), encodeI(0, 6, 4, 11, 0x03),
                                 encodeS(24, 2, 1, 2), encodeI(1, 0, 0, 12), encodeS(24, 2, 1, 2)}));
    machine.setRegister(1, riscv32::DISPLAY_BASE);
    machine.setRegister(2, 0x00112233U);
    machine.setRegister(5, riscv32::PALETTE_BASE + 4U);
    machine.setRegister(6, riscv32::FRAMEBUFFER_BASE);

    for (int i = 0; i < 12; ++i)
    {
        CHECK(machine.step());
    }

    CHECK(machine.registerValue(3) == riscv32::FRAMEBUFFER_WIDTH);
    CHECK(machine.registerValue(4) == riscv32::FRAMEBUFFER_HEIGHT);
    CHECK(machine.registerValue(7) == riscv32::FRAMEBUFFER_STRIDE);
    CHECK(machine.registerValue(8) == riscv32::DISPLAY_FORMAT_INDEXED8);
    CHECK(machine.registerValue(9) == riscv32::FRAMEBUFFER_BASE);
    CHECK(machine.registerValue(10) == riscv32::PALETTE_BASE);
    CHECK(machine.registerValue(11) == 0x33U);
    CHECK(machine.paletteColor(1) == 0x00112233U);
    CHECK(machine.framebuffer()[0] == 0x33U);

    const riscv32::Statistics& stats = machine.statistics();
    CHECK(stats.loads == 7U);
    CHECK(stats.stores == 4U);
    CHECK(stats.mmioReads == 7U);
    CHECK(stats.mmioWrites == 4U);
    CHECK(stats.framebufferReads == 1U);
    CHECK(stats.framebufferWrites == 1U);
    CHECK(stats.framebufferReadBytes == 1U);
    CHECK(stats.framebufferWrittenBytes == 1U);
    CHECK(stats.framesPresented == 2U);
    CHECK(stats.frameInstructions.size() == 2U);
    CHECK(stats.frameInstructions[0] == 10U);
    CHECK(stats.frameInstructions[1] == 2U);
    CHECK(stats.frameCycles.size() == 2U);
    CHECK(stats.frameCycles[0] == 10U);
    CHECK(stats.frameCycles[1] == 2U);

    riscv32::Machine readOnlyDisplay(4096);
    loadAndReset(readOnlyDisplay, words({encodeS(0, 2, 1, 2)}));
    readOnlyDisplay.setRegister(1, riscv32::DISPLAY_BASE);
    CHECK(!readOnlyDisplay.step());
    CHECK(readOnlyDisplay.error().find("read-only display") != std::string::npos);
}

void testBlitter()
{
    riscv32::Machine fill(4096);
    loadAndReset(fill, words({encodeS(4, 2, 1, 2), encodeS(12, 3, 1, 2), encodeS(16, 4, 1, 2), encodeS(20, 5, 1, 2),
                              encodeS(24, 6, 1, 2), encodeS(32, 7, 1, 2), encodeI(36, 1, 2, 8, 0x03),
                              encodeI(0, 0, 0, 0), encodeI(36, 1, 2, 9, 0x03), encodeI(36, 1, 2, 10, 0x03)}));
    fill.setRegister(1, riscv32::BLITTER_BASE);
    fill.setRegister(2, riscv32::FRAMEBUFFER_BASE);
    fill.setRegister(3, riscv32::FRAMEBUFFER_STRIDE);
    fill.setRegister(4, 2U);
    fill.setRegister(5, 2U);
    fill.setRegister(6, 0xabU);
    fill.setRegister(7, riscv32::BLITTER_COMMAND_FILL);

    for (int i = 0; i < 10; ++i)
    {
        CHECK(fill.step());
    }

    CHECK(fill.registerValue(8) == riscv32::BLITTER_STATUS_BUSY);
    CHECK(fill.registerValue(9) == riscv32::BLITTER_STATUS_BUSY);
    CHECK(fill.registerValue(10) == 0U);
    CHECK(fill.framebuffer()[0] == 0xabU);
    CHECK(fill.framebuffer()[1] == 0xabU);
    CHECK(fill.framebuffer()[riscv32::FRAMEBUFFER_STRIDE] == 0xabU);
    CHECK(fill.framebuffer()[riscv32::FRAMEBUFFER_STRIDE + 1U] == 0xabU);

    const riscv32::Statistics& fillStats = fill.statistics();
    CHECK(fillStats.blitterCommands == 1U);
    CHECK(fillStats.blitterFillCommands == 1U);
    CHECK(fillStats.blitterPixelsRequested == 4U);
    CHECK(fillStats.blitterPixelsWritten == 4U);
    CHECK(fillStats.blitterBytesRead == 0U);
    CHECK(fillStats.blitterBytesWritten == 4U);
    CHECK(fillStats.blitterCyclesBusy == 4U);
    CHECK(fillStats.framebufferWrites == 4U);

    riscv32::Machine transparentCopy(4096);
    loadAndReset(transparentCopy,
                 words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(8, 4, 1, 2), encodeS(12, 5, 1, 2),
                        encodeS(16, 6, 1, 2), encodeS(20, 7, 1, 2), encodeS(28, 8, 1, 2), encodeS(32, 9, 1, 2),
                        encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0),
                        encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(36, 1, 2, 10, 0x03)}));
    const std::vector<uint8_t> source = {0U, 2U, 3U, 0U};
    CHECK(transparentCopy.loadImage(riscv32::RAM_BASE, source));
    transparentCopy.setRegister(1, riscv32::BLITTER_BASE);
    transparentCopy.setRegister(2, riscv32::RAM_BASE);
    transparentCopy.setRegister(3, riscv32::FRAMEBUFFER_BASE + 100U);
    transparentCopy.setRegister(4, 2U);
    transparentCopy.setRegister(5, 2U);
    transparentCopy.setRegister(6, 2U);
    transparentCopy.setRegister(7, 2U);
    transparentCopy.setRegister(8, 0U);
    transparentCopy.setRegister(9, riscv32::BLITTER_COMMAND_COPY_TRANSPARENT);

    for (int i = 0; i < 16; ++i)
    {
        CHECK(transparentCopy.step());
    }

    CHECK(transparentCopy.registerValue(10) == 0U);
    CHECK(transparentCopy.framebuffer()[100] == 0U);
    CHECK(transparentCopy.framebuffer()[101] == 2U);
    CHECK(transparentCopy.framebuffer()[102] == 3U);
    CHECK(transparentCopy.framebuffer()[103] == 0U);

    const riscv32::Statistics& copyStats = transparentCopy.statistics();
    CHECK(copyStats.blitterCommands == 1U);
    CHECK(copyStats.blitterTransparentCopyCommands == 1U);
    CHECK(copyStats.blitterPixelsRequested == 4U);
    CHECK(copyStats.blitterPixelsWritten == 2U);
    CHECK(copyStats.blitterPixelsSkipped == 2U);
    CHECK(copyStats.blitterBytesRead == 4U);
    CHECK(copyStats.blitterBytesWritten == 2U);
    CHECK(copyStats.blitterCyclesBusy == 8U);
    CHECK(copyStats.framebufferWrites == 2U);

    riscv32::Machine transformCopy(4096);
    loadAndReset(transformCopy,
                 words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(8, 4, 1, 2), encodeS(12, 5, 1, 2),
                        encodeS(16, 6, 1, 2), encodeS(20, 7, 1, 2), encodeS(40, 8, 1, 2), encodeS(44, 9, 1, 2),
                        encodeS(32, 10, 1, 2), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0),
                        encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0), encodeI(0, 0, 0, 0),
                        encodeI(36, 1, 2, 11, 0x03)}));
    const std::vector<uint8_t> transformSource = {10U, 20U, 30U, 40U};
    const std::vector<uint8_t> transformLayer = {0U, 1U, 1U, 0U};
    CHECK(transformCopy.loadImage(riscv32::RAM_BASE, transformSource));
    CHECK(transformCopy.loadImage(riscv32::RAM_BASE + 16U, transformLayer));
    transformCopy.setRegister(1, riscv32::BLITTER_BASE);
    transformCopy.setRegister(2, riscv32::RAM_BASE);
    transformCopy.setRegister(3, riscv32::FRAMEBUFFER_BASE + 200U);
    transformCopy.setRegister(4, 2U);
    transformCopy.setRegister(5, 2U);
    transformCopy.setRegister(6, 2U);
    transformCopy.setRegister(7, 2U);
    transformCopy.setRegister(8, riscv32::RAM_BASE + 16U);
    transformCopy.setRegister(9, 2U);
    transformCopy.setRegister(10, riscv32::BLITTER_COMMAND_COPY_TRANSFORM);

    for (int i = 0; i < 17; ++i)
    {
        CHECK(transformCopy.step());
    }

    CHECK(transformCopy.registerValue(11) == 0U);
    CHECK(transformCopy.framebuffer()[200] == 10U);
    CHECK(transformCopy.framebuffer()[201] == 0U);
    CHECK(transformCopy.framebuffer()[202] == 0U);
    CHECK(transformCopy.framebuffer()[203] == 40U);

    const riscv32::Statistics& transformStats = transformCopy.statistics();
    CHECK(transformStats.blitterCommands == 1U);
    CHECK(transformStats.blitterTransformCopyCommands == 1U);
    CHECK(transformStats.blitterPixelsRequested == 4U);
    CHECK(transformStats.blitterPixelsWritten == 2U);
    CHECK(transformStats.blitterPixelsSkipped == 2U);
    CHECK(transformStats.blitterBytesRead == 6U);
    CHECK(transformStats.blitterBytesWritten == 2U);
    CHECK(transformStats.blitterCyclesBusy == 8U);
    CHECK(transformStats.framebufferWrites == 2U);

    riscv32::Machine unsupportedTransform(4096);
    loadAndReset(unsupportedTransform, words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(8, 4, 1, 2),
                                              encodeS(12, 5, 1, 2), encodeS(16, 6, 1, 2), encodeS(20, 7, 1, 2),
                                              encodeS(40, 8, 1, 2), encodeS(44, 9, 1, 2), encodeS(32, 10, 1, 2)}));
    CHECK(unsupportedTransform.loadImage(riscv32::RAM_BASE, std::vector<uint8_t>{10U}));
    CHECK(unsupportedTransform.loadImage(riscv32::RAM_BASE + 16U, std::vector<uint8_t>{2U}));
    unsupportedTransform.setRegister(1, riscv32::BLITTER_BASE);
    unsupportedTransform.setRegister(2, riscv32::RAM_BASE);
    unsupportedTransform.setRegister(3, riscv32::FRAMEBUFFER_BASE + 300U);
    unsupportedTransform.setRegister(4, 1U);
    unsupportedTransform.setRegister(5, 1U);
    unsupportedTransform.setRegister(6, 1U);
    unsupportedTransform.setRegister(7, 1U);
    unsupportedTransform.setRegister(8, riscv32::RAM_BASE + 16U);
    unsupportedTransform.setRegister(9, 1U);
    unsupportedTransform.setRegister(10, riscv32::BLITTER_COMMAND_COPY_TRANSFORM);
    for (int i = 0; i < 9; ++i)
    {
        CHECK(unsupportedTransform.step());
    }
    CHECK(!unsupportedTransform.step());
    CHECK(unsupportedTransform.error().find("Unsupported blitter transform value") != std::string::npos);
}

void testBlockStorage()
{
    std::vector<uint8_t> image(2U * riscv32::STORAGE_SECTOR_SIZE);
    for (std::size_t i = 0; i < image.size(); ++i)
    {
        image[i] = static_cast<uint8_t>((i * 37U + 11U) & 0xffU);
    }

    riscv32::Machine machine(4096);
    machine.mountStorageImage(image);
    loadAndReset(machine, words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(8, 4, 1, 2), encodeS(12, 5, 1, 2),
                                 encodeS(16, 6, 1, 2), encodeI(20, 1, 2, 7, 0x03), encodeI(2, 7, 7, 8),
                                 encodeB(-8, 0, 8, 1), encodeI(36, 1, 2, 9, 0x03), encodeI(24, 1, 2, 10, 0x03),
                                 encodeI(28, 1, 2, 11, 0x03), 0x00100073U}));
    constexpr uint32_t destination = riscv32::RAM_BASE + 512U;
    machine.setRegister(1, riscv32::STORAGE_BASE);
    machine.setRegister(2, 1U);
    machine.setRegister(3, 0U);
    machine.setRegister(4, destination);
    machine.setRegister(5, 1U);
    machine.setRegister(6, riscv32::STORAGE_COMMAND_READ);

    for (int i = 0; i < 1000 && machine.step(); ++i)
    {
    }

    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.storageSectorCount() == 2U);
    CHECK(machine.registerValue(7) == riscv32::STORAGE_STATUS_PRESENT);
    CHECK(machine.registerValue(8) == 0U);
    CHECK(machine.registerValue(9) == riscv32::STORAGE_ERROR_NONE);
    CHECK(machine.registerValue(10) == riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.registerValue(11) == 2U);
    const std::size_t sourceOffset = riscv32::STORAGE_SECTOR_SIZE;
    const uint32_t expected = static_cast<uint32_t>(image[sourceOffset]) |
                              (static_cast<uint32_t>(image[sourceOffset + 1U]) << 8U) |
                              (static_cast<uint32_t>(image[sourceOffset + 2U]) << 16U) |
                              (static_cast<uint32_t>(image[sourceOffset + 3U]) << 24U);
    CHECK(machine.debugRead32(destination) == expected);
    CHECK(machine.statistics().storageReadCommands == 1U);
    CHECK(machine.statistics().storageDmaReadCommands == 1U);
    CHECK(machine.statistics().storagePioReadCommands == 0U);
    CHECK(machine.statistics().storageCompletedCommands == 1U);
    CHECK(machine.statistics().storageSectorsRead == 1U);
    CHECK(machine.statistics().storageBytesRead == riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.statistics().storageCyclesBusy == riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.statistics().storageErrors == 0U);

    std::vector<uint8_t> replacement(riscv32::STORAGE_SECTOR_SIZE);
    for (std::size_t i = 0; i < replacement.size(); ++i)
    {
        replacement[i] = static_cast<uint8_t>((i * 19U + 3U) & 0xffU);
    }
    constexpr uint32_t source = riscv32::RAM_BASE + 1024U;
    loadAndReset(machine, words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(8, 4, 1, 2), encodeS(12, 5, 1, 2),
                                 encodeS(16, 6, 1, 2), encodeI(20, 1, 2, 7, 0x03), encodeI(2, 7, 7, 8),
                                 encodeB(-8, 0, 8, 1), 0x00100073U}));
    CHECK(machine.loadImage(source, replacement));
    machine.setRegister(1, riscv32::STORAGE_BASE);
    machine.setRegister(2, 0U);
    machine.setRegister(3, 0U);
    machine.setRegister(4, source);
    machine.setRegister(5, 1U);
    machine.setRegister(6, riscv32::STORAGE_COMMAND_WRITE);
    for (int i = 0; i < 1000 && machine.step(); ++i)
    {
    }
    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.storageDirty());
    CHECK(std::equal(replacement.begin(), replacement.end(), machine.storageImage().begin()));
    CHECK(machine.statistics().storageWriteCommands == 1U);
    CHECK(machine.statistics().storageSectorsWritten == 1U);
    CHECK(machine.statistics().storageBytesWritten == riscv32::STORAGE_SECTOR_SIZE);

    riscv32::Machine noMedia(4096);
    loadAndReset(noMedia, words({encodeS(16, 2, 1, 2), encodeI(20, 1, 2, 3, 0x03), encodeI(36, 1, 2, 4, 0x03)}));
    noMedia.setRegister(1, riscv32::STORAGE_BASE);
    noMedia.setRegister(2, riscv32::STORAGE_COMMAND_READ);
    CHECK(noMedia.step());
    CHECK(noMedia.step());
    CHECK(noMedia.step());
    CHECK(noMedia.registerValue(3) == riscv32::STORAGE_STATUS_ERROR);
    CHECK(noMedia.registerValue(4) == riscv32::STORAGE_ERROR_NO_MEDIA);
    CHECK(noMedia.statistics().storageErrors == 1U);
}

void testBlockStoragePio()
{
    std::vector<uint8_t> image(2U * riscv32::STORAGE_SECTOR_SIZE);
    for (std::size_t i = 0U; i < image.size(); ++i)
    {
        image[i] = static_cast<uint8_t>((i * 41U + 13U) & 0xffU);
    }

    riscv32::Machine machine(4096);
    machine.mountStorageImage(image);
    loadAndReset(machine, words({encodeS(0, 2, 1, 2), encodeS(4, 3, 1, 2), encodeS(12, 4, 1, 2), encodeS(16, 5, 1, 2),
                                 encodeI(20, 1, 2, 8, 0x03), encodeI(riscv32::STORAGE_STATUS_DATA_READY, 8, 7, 9),
                                 encodeB(-8, 0, 9, 0), encodeI(48, 1, 2, 10, 0x03), encodeS(0, 10, 6, 0),
                                 encodeI(1, 6, 0, 6), encodeI(-1, 7, 0, 7), encodeB(-28, 0, 7, 1),
                                 encodeI(52, 1, 2, 11, 0x03), encodeI(20, 1, 2, 12, 0x03), 0x00100073U}));
    constexpr uint32_t destination = riscv32::RAM_BASE + 512U;
    machine.setRegister(1, riscv32::STORAGE_BASE);
    machine.setRegister(2, 1U);
    machine.setRegister(4, 1U);
    machine.setRegister(5, riscv32::STORAGE_COMMAND_READ_PIO);
    machine.setRegister(6, destination);
    machine.setRegister(7, riscv32::STORAGE_SECTOR_SIZE);

    for (int i = 0; i < 10000 && machine.step(); ++i)
    {
    }

    if (machine.stopReason() != riscv32::StopReason::ebreak)
    {
        std::cerr << "PIO test stopped at pc=" << machine.programCounter() << ": " << machine.error() << '\n';
    }
    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.registerValue(11) == 0U);
    CHECK(machine.registerValue(12) == riscv32::STORAGE_STATUS_PRESENT);
    const std::size_t sourceOffset = riscv32::STORAGE_SECTOR_SIZE;
    for (std::size_t offset = 0U; offset < riscv32::STORAGE_SECTOR_SIZE; offset += sizeof(uint32_t))
    {
        const uint32_t expected = static_cast<uint32_t>(image[sourceOffset + offset]) |
                                  (static_cast<uint32_t>(image[sourceOffset + offset + 1U]) << 8U) |
                                  (static_cast<uint32_t>(image[sourceOffset + offset + 2U]) << 16U) |
                                  (static_cast<uint32_t>(image[sourceOffset + offset + 3U]) << 24U);
        CHECK(machine.debugRead32(destination + static_cast<uint32_t>(offset)) == expected);
    }
    CHECK(machine.statistics().storageReadCommands == 1U);
    CHECK(machine.statistics().storageDmaReadCommands == 0U);
    CHECK(machine.statistics().storagePioReadCommands == 1U);
    CHECK(machine.statistics().storageCompletedCommands == 1U);
    CHECK(machine.statistics().storageSectorsRead == 1U);
    CHECK(machine.statistics().storageBytesRead == riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.statistics().storageCyclesBusy > riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.statistics().storageErrors == 0U);
}

void testBlockStorageInterrupt()
{
    constexpr uint32_t csrMstatus = 0x300U;
    constexpr uint32_t csrMie = 0x304U;
    constexpr uint32_t csrMtvec = 0x305U;
    constexpr uint32_t csrMcause = 0x342U;
    constexpr uint32_t csrMip = 0x344U;
    constexpr uint32_t machineInterruptEnable = 1U << 3U;
    constexpr uint32_t machineExternalInterruptEnable = 1U << 11U;
    constexpr uint32_t machineExternalInterruptPending = 1U << 11U;
    constexpr uint32_t machineExternalInterruptCause = 0x8000000bU;
    constexpr uint32_t handlerAddress = 48U;
    constexpr uint32_t destination = riscv32::RAM_BASE + 512U;

    std::vector<uint8_t> image(riscv32::STORAGE_SECTOR_SIZE);
    for (std::size_t i = 0U; i < image.size(); ++i)
    {
        image[i] = static_cast<uint8_t>((i * 29U + 7U) & 0xffU);
    }

    riscv32::Machine machine(4096);
    machine.mountStorageImage(image);
    loadAndReset(machine, words({encodeS(0, 2, 1, 2), encodeS(4, 2, 1, 2), encodeS(8, 4, 1, 2), encodeS(12, 5, 1, 2),
                                 encodeS(40, 7, 1, 2), encodeCsr(csrMtvec, 8, 1, 0), encodeCsr(csrMie, 9, 2, 0),
                                 encodeCsr(csrMstatus, 10, 2, 0), encodeS(16, 6, 1, 2), 0x10500073U, 0x00100073U,
                                 encodeI(0, 0, 0, 0), encodeCsr(csrMcause, 0, 2, 11), encodeCsr(csrMip, 0, 2, 13),
                                 encodeS(44, 12, 1, 2), 0x30200073U}));
    machine.setRegister(1, riscv32::STORAGE_BASE);
    machine.setRegister(2, 0U);
    machine.setRegister(4, destination);
    machine.setRegister(5, 1U);
    machine.setRegister(6, riscv32::STORAGE_COMMAND_READ);
    machine.setRegister(7, riscv32::STORAGE_INTERRUPT_COMPLETION);
    machine.setRegister(8, handlerAddress);
    machine.setRegister(9, machineExternalInterruptEnable);
    machine.setRegister(10, machineInterruptEnable);
    machine.setRegister(12, riscv32::STORAGE_INTERRUPT_COMPLETION);

    for (int i = 0; i < 32 && machine.step(); ++i)
    {
    }

    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.registerValue(11) == machineExternalInterruptCause);
    CHECK(machine.registerValue(13) == machineExternalInterruptPending);
    const uint32_t expected = static_cast<uint32_t>(image[0]) | (static_cast<uint32_t>(image[1]) << 8U) |
                              (static_cast<uint32_t>(image[2]) << 16U) | (static_cast<uint32_t>(image[3]) << 24U);
    CHECK(machine.debugRead32(destination) == expected);
    CHECK(machine.statistics().storageCompletedCommands == 1U);
    CHECK(machine.statistics().storageCyclesBusy == riscv32::STORAGE_SECTOR_SIZE);
    CHECK(machine.statistics().machineExternalInterrupts == 1U);
    CHECK(machine.statistics().machineTimerInterrupts == 0U);
    CHECK(machine.statistics().idleCycles == 510U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::WFI) == 1U);
    CHECK(instructionCount(machine, riscv32::InstructionKind::MRET) == 1U);
}

void testInputController()
{
    riscv32::Machine machine(4096);
    loadAndReset(machine, words({encodeI(0, 1, 2, 3, 0x03), encodeI(4, 1, 2, 4, 0x03), encodeI(4, 1, 2, 5, 0x03),
                                 encodeI(0, 1, 2, 6, 0x03), encodeI(8, 1, 2, 7, 0x03), encodeI(12, 1, 2, 8, 0x03),
                                 encodeI(16, 1, 2, 9, 0x03), encodeI(20, 1, 2, 10, 0x03), encodeI(24, 1, 2, 11, 0x03),
                                 encodeS(28, 2, 1, 2), encodeI(20, 1, 2, 12, 0x03), encodeI(24, 1, 2, 13, 0x03)}));
    machine.setRegister(1, riscv32::INPUT_BASE);
    machine.setRegister(2, riscv32::INPUT_CONTROL_CLEAR_WHEEL | riscv32::INPUT_CONTROL_NEXT_MOUSE);
    machine.pushKeyEvent(0x04U, true);
    machine.pushKeyEvent(0x04U, false);
    machine.setMouseState(123U, 321U, riscv32::MOUSE_BUTTON_LEFT | riscv32::MOUSE_BUTTON_RIGHT);
    machine.addMouseWheel(-2);

    for (int i = 0; i < 12; ++i)
    {
        CHECK(machine.step());
    }

    CHECK(machine.registerValue(3) == 2U);
    CHECK(machine.registerValue(4) == (0x04U | riscv32::KEY_EVENT_PRESSED));
    CHECK(machine.registerValue(5) == 0x04U);
    CHECK(machine.registerValue(6) == 0U);
    CHECK(machine.registerValue(7) == 123U);
    CHECK(machine.registerValue(8) == 321U);
    CHECK(machine.registerValue(9) == (riscv32::MOUSE_BUTTON_LEFT | riscv32::MOUSE_BUTTON_RIGHT));
    CHECK(machine.registerValue(10) == static_cast<uint32_t>(-2));
    CHECK(machine.registerValue(11) == 1U);
    CHECK(machine.registerValue(12) == 0U);
    CHECK(machine.registerValue(13) == 2U);

    const riscv32::Statistics& stats = machine.statistics();
    CHECK(stats.loads == 11U);
    CHECK(stats.stores == 1U);
    CHECK(stats.mmioReads == 11U);
    CHECK(stats.mmioWrites == 1U);
    CHECK(stats.keyboardEvents == 2U);
    CHECK(stats.keyboardEventsDropped == 0U);
    CHECK(stats.mouseEvents == 2U);

    riscv32::Machine mouseClick(4096);
    loadAndReset(mouseClick,
                 words({encodeI(24, 1, 2, 3, 0x03), encodeI(8, 1, 2, 4, 0x03), encodeI(12, 1, 2, 5, 0x03),
                        encodeI(16, 1, 2, 6, 0x03), encodeS(28, 2, 1, 2), encodeI(24, 1, 2, 7, 0x03),
                        encodeI(8, 1, 2, 8, 0x03), encodeI(12, 1, 2, 9, 0x03), encodeI(16, 1, 2, 10, 0x03)}));
    mouseClick.setRegister(1, riscv32::INPUT_BASE);
    mouseClick.setRegister(2, riscv32::INPUT_CONTROL_NEXT_MOUSE);
    mouseClick.setMouseState(200U, 100U, riscv32::MOUSE_BUTTON_LEFT);
    mouseClick.setMouseState(201U, 101U, 0U);

    for (int i = 0; i < 9; ++i)
    {
        CHECK(mouseClick.step());
    }

    CHECK(mouseClick.registerValue(3) == 1U);
    CHECK(mouseClick.registerValue(4) == 200U);
    CHECK(mouseClick.registerValue(5) == 100U);
    CHECK(mouseClick.registerValue(6) == riscv32::MOUSE_BUTTON_LEFT);
    CHECK(mouseClick.registerValue(7) == 2U);
    CHECK(mouseClick.registerValue(8) == 201U);
    CHECK(mouseClick.registerValue(9) == 101U);
    CHECK(mouseClick.registerValue(10) == 0U);

    riscv32::Machine overflow(4096);
    loadAndReset(overflow, words({encodeI(0, 1, 2, 3, 0x03)}));
    overflow.setRegister(1, riscv32::INPUT_BASE);
    for (std::size_t i = 0; i <= riscv32::KEYBOARD_QUEUE_CAPACITY; ++i)
    {
        overflow.pushKeyEvent(0x04U, true);
    }
    CHECK(overflow.step());
    CHECK((overflow.registerValue(3) & riscv32::KEYBOARD_STATUS_COUNT_MASK) == riscv32::KEYBOARD_QUEUE_CAPACITY);
    CHECK((overflow.registerValue(3) & riscv32::KEYBOARD_STATUS_OVERFLOW) != 0U);
    CHECK(overflow.statistics().keyboardEvents == riscv32::KEYBOARD_QUEUE_CAPACITY + 1U);
    CHECK(overflow.statistics().keyboardEventsDropped == 1U);
}

std::vector<uint8_t> makeElf(const std::vector<uint8_t>& program, const uint32_t memorySize)
{
    constexpr uint32_t dataOffset = 84;
    std::vector<uint8_t> elf(dataOffset, 0);
    elf[0] = 0x7f;
    elf[1] = 'E';
    elf[2] = 'L';
    elf[3] = 'F';
    elf[4] = 1;
    elf[5] = 1;
    elf[6] = 1;
    put16(elf, 16, 2);
    put16(elf, 18, 243);
    put32(elf, 20, 1);
    put32(elf, 24, 0);
    put32(elf, 28, 52);
    put16(elf, 40, 52);
    put16(elf, 42, 32);
    put16(elf, 44, 1);
    put32(elf, 52, 1);
    put32(elf, 56, dataOffset);
    put32(elf, 60, 0);
    put32(elf, 68, static_cast<uint32_t>(program.size()));
    put32(elf, 72, memorySize);
    put32(elf, 76, 5);
    put32(elf, 80, 4);
    elf.insert(elf.end(), program.begin(), program.end());
    return elf;
}

std::vector<uint8_t> makeElfWithSymbols(const std::vector<uint8_t>& program)
{
    constexpr uint32_t sectionHeaderSize = 40U;
    constexpr uint32_t symbolEntrySize = 16U;
    std::vector<uint8_t> elf = makeElf(program, static_cast<uint32_t>(program.size()));

    const uint32_t stringTableOffset = static_cast<uint32_t>(elf.size());
    const std::string stringTable{"\0first\0_ZN8fheroes24BlitEv\0", 27U};
    elf.insert(elf.end(), stringTable.begin(), stringTable.end());
    while (elf.size() % 4U != 0U)
    {
        elf.push_back(0U);
    }

    const uint32_t symbolTableOffset = static_cast<uint32_t>(elf.size());
    elf.resize(elf.size() + symbolEntrySize * 3U, 0U);
    put32(elf, symbolTableOffset + symbolEntrySize, 1U);
    put32(elf, symbolTableOffset + symbolEntrySize + 4U, 0U);
    put32(elf, symbolTableOffset + symbolEntrySize + 8U, 8U);
    elf[symbolTableOffset + symbolEntrySize + 12U] = 0x12U;
    put16(elf, symbolTableOffset + symbolEntrySize + 14U, 1U);
    put32(elf, symbolTableOffset + symbolEntrySize * 2U, 7U);
    put32(elf, symbolTableOffset + symbolEntrySize * 2U + 4U, 8U);
    put32(elf, symbolTableOffset + symbolEntrySize * 2U + 8U, 4U);
    elf[symbolTableOffset + symbolEntrySize * 2U + 12U] = 0x12U;
    put16(elf, symbolTableOffset + symbolEntrySize * 2U + 14U, 1U);

    const uint32_t sectionHeaderOffset = static_cast<uint32_t>(elf.size());
    elf.resize(elf.size() + sectionHeaderSize * 3U, 0U);
    const uint32_t stringSection = sectionHeaderOffset + sectionHeaderSize;
    put32(elf, stringSection + 4U, 3U);
    put32(elf, stringSection + 16U, stringTableOffset);
    put32(elf, stringSection + 20U, static_cast<uint32_t>(stringTable.size()));
    const uint32_t symbolSection = sectionHeaderOffset + sectionHeaderSize * 2U;
    put32(elf, symbolSection + 4U, 2U);
    put32(elf, symbolSection + 16U, symbolTableOffset);
    put32(elf, symbolSection + 20U, symbolEntrySize * 3U);
    put32(elf, symbolSection + 24U, 1U);
    put32(elf, symbolSection + 36U, symbolEntrySize);

    put32(elf, 32U, sectionHeaderOffset);
    put16(elf, 46U, sectionHeaderSize);
    put16(elf, 48U, 3U);
    return elf;
}

void testElfSymbolsAndFunctionProfiler()
{
    riscv32::Machine machine(4096);
    const std::vector<uint8_t> program = words({encodeI(1, 0, 0, 1), encodeI(1, 1, 0, 1), 0x00100073U});
    const riscv32::ElfLoadResult result = riscv32::loadElf(makeElfWithSymbols(program), machine);
    CHECK(result.success);
    CHECK(result.functionSymbols.size() == 2U);
    CHECK(result.functionSymbols[0].name == "first");
    CHECK(result.functionSymbols[0].address == 0U);
    CHECK(result.functionSymbols[0].size == 8U);
    CHECK(result.functionSymbols[1].name == "_ZN8fheroes24BlitEv");
    CHECK(riscv32::functionDisplayName(result.functionSymbols[1].name) == "fheroes2::Blit");
    CHECK(riscv32::functionDisplayName("_Znwj") == "operator new");

    riscv32::FunctionProfiler profiler(result.functionSymbols);
    profiler.record(0U);
    profiler.record(4U);
    profiler.record(8U);
    profiler.record(12U);
    CHECK(profiler.symbolCount() == 2U);
    CHECK(profiler.sampledInstructions() == 4U);
    CHECK(profiler.attributedInstructions() == 3U);
    CHECK(profiler.unattributedInstructions() == 1U);
    const std::vector<riscv32::FunctionProfileEntry> hottest = profiler.hottest(1U);
    CHECK(hottest.size() == 1U);
    CHECK(hottest[0].symbol.name == "first");
    CHECK(hottest[0].instructions == 2U);
}

void testElfAndUartIntegration()
{
    const std::vector<uint8_t> program =
        words({0x100002b7U, encodeI('O', 0, 0, 6), encodeS(0, 6, 5, 2), encodeI('K', 0, 0, 6), encodeS(0, 6, 5, 2),
               encodeI('\n', 0, 0, 6), encodeS(0, 6, 5, 2), 0x00100073U});
    riscv32::Machine machine(4096);
    std::string output;
    machine.setUartOutput([&output](const uint8_t byte) { output.push_back(static_cast<char>(byte)); });

    const riscv32::ElfLoadResult result =
        riscv32::loadElf(makeElf(program, static_cast<uint32_t>(program.size() + 4U)), machine);
    CHECK(result.success);
    CHECK(result.loadedSegments == 1U);
    while (machine.step())
    {
    }
    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.lastInstructionAddress() == program.size() - 4U);
    CHECK(output == "OK\n");
    CHECK(machine.statistics().mmioWrites == 3U);
    CHECK(machine.debugRead32(static_cast<uint32_t>(program.size())) == 0U);
}

void testAudio()
{
    riscv32::Machine machine(4096U, false, 1000000U);
    const std::vector<uint8_t> samples{0U, 128U, 255U, 128U};
    const auto writeAudioRegister = [](int offset, uint32_t source) { return encodeS(offset, source, 1, 2); };
    loadAndReset(machine, words({writeAudioRegister(0, 3), writeAudioRegister(4, 4), writeAudioRegister(8, 5), writeAudioRegister(12, 6),
                                 writeAudioRegister(16, 7), writeAudioRegister(20, 8), encodeI(24, 1, 2, 9, 0x03),
                                 writeAudioRegister(20, 10), encodeI(24, 1, 2, 11, 0x03), 0x00100073U}));
    CHECK(machine.loadImage(riscv32::RAM_BASE, samples));
    machine.setRegister(1, riscv32::AUDIO_BASE);
    machine.setRegister(3, riscv32::RAM_BASE);
    machine.setRegister(4, static_cast<uint32_t>(samples.size()));
    machine.setRegister(5, 8000U);
    machine.setRegister(6, 1U);
    machine.setRegister(7, 60U);
    machine.setRegister(8, riscv32::AUDIO_LOOP);
    machine.setRegister(10, riscv32::AUDIO_STOP);

    unsigned starts = 0;
    unsigned stops = 0;
    machine.setAudioOutput([&](uint32_t voice, const uint8_t* data, uint32_t size, uint32_t rate, uint32_t volume, bool loop)
    {
        CHECK(voice == 1U);
        if (data == nullptr)
        {
            ++stops;
            return;
        }
        ++starts;
        CHECK(size == samples.size());
        CHECK(std::equal(samples.begin(), samples.end(), data, data + size));
        CHECK(rate == 8000U);
        CHECK(volume == 60U);
        CHECK(loop);
    });
    while (machine.step())
    {
    }
    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(starts == 1U);
    CHECK(stops == 1U);
    CHECK(machine.registerValue(9) == (riscv32::AUDIO_PRESENT | riscv32::AUDIO_BUSY));
    CHECK(machine.registerValue(11) == riscv32::AUDIO_PRESENT);
    CHECK(machine.statistics().audioSamplesSubmitted[0] == 0U);
    CHECK(machine.statistics().audioSamplesSubmitted[1] == samples.size());
}

void testStackDiagnostics()
{
    constexpr uint32_t loadStackTopIntoSp = 0x88000137U;
    riscv32::Machine machine;
    loadAndReset(machine, words({loadStackTopIntoSp, encodeI(-64, 2, 0, 2), encodeS(0, 0, 2, 2), 0x00100073U}));
    while (machine.step())
    {
    }

    CHECK(machine.stopReason() == riscv32::StopReason::ebreak);
    CHECK(machine.stackDiagnosticsAvailable());
    CHECK(machine.stackTrackingActive());
    CHECK(machine.stackHighWaterBytes() == 64U);
    CHECK(machine.stackGuardIntact());

    loadAndReset(machine, words({loadStackTopIntoSp, encodeI(0, 0, 0, 0)}));
    CHECK(machine.step());
    machine.setRegister(2, riscv32::DEFAULT_STACK_BOTTOM - 4U);
    CHECK(!machine.step());
    CHECK(machine.stopReason() == riscv32::StopReason::fault);
    CHECK(machine.error().find("Stack pointer left") != std::string::npos);
    CHECK(!machine.stackGuardIntact());

    loadAndReset(machine, words({loadStackTopIntoSp, encodeS(0, 3, 1, 2)}));
    machine.setRegister(1, riscv32::STACK_GUARD_BASE);
    machine.setRegister(3, 0x12345678U);
    CHECK(machine.step());
    CHECK(!machine.step());
    CHECK(machine.stopReason() == riscv32::StopReason::fault);
    CHECK(machine.error().find("stack guard") != std::string::npos);
    CHECK(!machine.stackGuardIntact());
}

void testFaults()
{
    riscv32::Machine misaligned(4096);
    loadAndReset(misaligned, words({encodeI(1, 0, 2, 1, 0x03)}));
    CHECK(!misaligned.step());
    CHECK(misaligned.stopReason() == riscv32::StopReason::fault);
    CHECK(misaligned.error().find("Misaligned") != std::string::npos);

    riscv32::Machine readOnly(4096);
    loadAndReset(readOnly, words({encodeS(0, 2, 1, 2)}));
    readOnly.setRegister(1, riscv32::ROM_BASE);
    readOnly.setRegister(2, 0x12345678U);
    CHECK(!readOnly.step());
    CHECK(readOnly.error().find("read-only ROM") != std::string::npos);

    riscv32::Machine illegal(4096);
    loadAndReset(illegal, words({0xffffffffU}));
    CHECK(!illegal.step());
    CHECK(illegal.error().find("Illegal instruction") != std::string::npos);
    CHECK(illegal.statistics().instructionCounts[static_cast<std::size_t>(riscv32::InstructionKind::ILLEGAL)] == 1U);
}
} // namespace

int main()
{
    testUpperAndImmediateInstructions();
    testRegisterInstructions();
    testLoadsStoresAndBranches();
    testAllBranchConditions();
    testStoreWidthsAndSystemInstructions();
    testJumpsAndStops();
    testMExtension();
    testInstructionStatistics();
    testCsrInstructions();
    testTimer();
    testTimerInterrupt();
    testDisplay();
    testBlitter();
    testBlockStorage();
    testBlockStoragePio();
    testBlockStorageInterrupt();
    testAudio();
    testInputController();
    testElfAndUartIntegration();
    testElfSymbolsAndFunctionProfiler();
    testStackDiagnostics();
    testFaults();

    if (failures != 0)
    {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All RV32 emulator tests passed\n";
    return 0;
}
