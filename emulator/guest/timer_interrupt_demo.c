#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)
#define TIMER_CYCLES_LOW (*(volatile const uint32_t*)0x10001000u)
#define TIMER_CYCLES_HIGH (*(volatile const uint32_t*)0x10001004u)
#define TIMER_COMPARE_LOW (*(volatile uint32_t*)0x10001018u)
#define TIMER_COMPARE_HIGH (*(volatile uint32_t*)0x1000101cu)

#define MSTATUS_MIE (1u << 3u)
#define MIE_MTIE (1u << 7u)
#define TICK_INTERVAL_CYCLES 166667u
#define EXPECTED_TICKS 5u

static volatile uint32_t timer_ticks;
static uint64_t next_compare;

void timer_interrupt_body(void);
void timer_interrupt_handler(void);

__asm__(".section .text.timer_interrupt_handler,\"ax\",@progbits\n"
        ".align 2\n"
        ".globl timer_interrupt_handler\n"
        ".type timer_interrupt_handler, @function\n"
        "timer_interrupt_handler:\n"
        "  addi sp, sp, -64\n"
        "  sw ra, 0(sp)\n"
        "  sw t0, 4(sp)\n"
        "  sw t1, 8(sp)\n"
        "  sw t2, 12(sp)\n"
        "  sw t3, 16(sp)\n"
        "  sw t4, 20(sp)\n"
        "  sw t5, 24(sp)\n"
        "  sw t6, 28(sp)\n"
        "  sw a0, 32(sp)\n"
        "  sw a1, 36(sp)\n"
        "  sw a2, 40(sp)\n"
        "  sw a3, 44(sp)\n"
        "  sw a4, 48(sp)\n"
        "  sw a5, 52(sp)\n"
        "  sw a6, 56(sp)\n"
        "  sw a7, 60(sp)\n"
        "  call timer_interrupt_body\n"
        "  lw ra, 0(sp)\n"
        "  lw t0, 4(sp)\n"
        "  lw t1, 8(sp)\n"
        "  lw t2, 12(sp)\n"
        "  lw t3, 16(sp)\n"
        "  lw t4, 20(sp)\n"
        "  lw t5, 24(sp)\n"
        "  lw t6, 28(sp)\n"
        "  lw a0, 32(sp)\n"
        "  lw a1, 36(sp)\n"
        "  lw a2, 40(sp)\n"
        "  lw a3, 44(sp)\n"
        "  lw a4, 48(sp)\n"
        "  lw a5, 52(sp)\n"
        "  lw a6, 56(sp)\n"
        "  lw a7, 60(sp)\n"
        "  addi sp, sp, 64\n"
        "  mret\n"
        ".size timer_interrupt_handler, .-timer_interrupt_handler\n");

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static uint64_t read_timer_cycles(void)
{
    uint32_t highBefore;
    uint32_t low;
    uint32_t highAfter;
    do
    {
        highBefore = TIMER_CYCLES_HIGH;
        low = TIMER_CYCLES_LOW;
        highAfter = TIMER_CYCLES_HIGH;
    } while (highBefore != highAfter);
    return ((uint64_t)highAfter << 32u) | low;
}

static void set_timer_compare(const uint64_t value)
{
    TIMER_COMPARE_LOW = 0xffffffffu;
    TIMER_COMPARE_HIGH = (uint32_t)(value >> 32u);
    TIMER_COMPARE_LOW = (uint32_t)value;
}

static void enable_timer_interrupts(void)
{
    const uint32_t timerEnable = MIE_MTIE;
    const uint32_t globalEnable = MSTATUS_MIE;
    __asm__ volatile("csrw mtvec, %0" : : "r"((uint32_t)(uintptr_t)timer_interrupt_handler) : "memory");
    __asm__ volatile("csrs mie, %0" : : "r"(timerEnable) : "memory");
    __asm__ volatile("csrs mstatus, %0" : : "r"(globalEnable) : "memory");
}

static void disable_timer_interrupts(void)
{
    const uint32_t timerEnable = MIE_MTIE;
    const uint32_t globalEnable = MSTATUS_MIE;
    __asm__ volatile("csrc mstatus, %0" : : "r"(globalEnable) : "memory");
    __asm__ volatile("csrc mie, %0" : : "r"(timerEnable) : "memory");
}

void timer_interrupt_body(void)
{
    ++timer_ticks;
    next_compare += TICK_INTERVAL_CYCLES;
    set_timer_compare(next_compare);
}

int main(void)
{
    timer_ticks = 0u;
    next_compare = read_timer_cycles() + TICK_INTERVAL_CYCLES;
    set_timer_compare(next_compare);
    enable_timer_interrupts();

    while (timer_ticks < EXPECTED_TICKS)
    {
        __asm__ volatile("wfi" : : : "memory");
    }

    disable_timer_interrupts();
    uart_puts("Timer interrupts OK\n");
    return 0;
}
