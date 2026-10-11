#include "block_storage.h"

#include <stdint.h>

#define UART_TX (*(volatile uint32_t*)0x10000000u)

#define MSTATUS_MIE (1u << 3u)
#define MIE_MEIE (1u << 11u)
#define MACHINE_EXTERNAL_INTERRUPT_CAUSE 0x8000000bu

static uint8_t sector[BLOCK_STORAGE_SECTOR_SIZE];
static volatile uint32_t storageInterruptCount;
static volatile uint32_t unexpectedInterrupt;

void storage_interrupt_body(void);
void storage_interrupt_handler(void);

__asm__(".section .text.storage_interrupt_handler,\"ax\",@progbits\n"
        ".align 2\n"
        ".globl storage_interrupt_handler\n"
        ".type storage_interrupt_handler, @function\n"
        "storage_interrupt_handler:\n"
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
        "  call storage_interrupt_body\n"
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
        ".size storage_interrupt_handler, .-storage_interrupt_handler\n");

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TX = (uint8_t)*text;
        ++text;
    }
}

static int matches_test_image(void)
{
    static const char expected[] = "RV32 block storage test sector";
    for (uint32_t i = 0u; i < sizeof(expected) - 1u; ++i)
    {
        if (sector[i] != (uint8_t)expected[i])
        {
            return 0;
        }
    }
    return 1;
}

static void enable_storage_interrupts(void)
{
    const uint32_t externalEnable = MIE_MEIE;
    const uint32_t globalEnable = MSTATUS_MIE;
    block_storage_acknowledge_completion_interrupt();
    block_storage_set_completion_interrupt_enabled(1);
    __asm__ volatile("csrw mtvec, %0" : : "r"((uint32_t)(uintptr_t)storage_interrupt_handler) : "memory");
    __asm__ volatile("csrs mie, %0" : : "r"(externalEnable) : "memory");
    __asm__ volatile("csrs mstatus, %0" : : "r"(globalEnable) : "memory");
}

static void disable_storage_interrupts(void)
{
    const uint32_t externalEnable = MIE_MEIE;
    const uint32_t globalEnable = MSTATUS_MIE;
    __asm__ volatile("csrc mstatus, %0" : : "r"(globalEnable) : "memory");
    __asm__ volatile("csrc mie, %0" : : "r"(externalEnable) : "memory");
    block_storage_set_completion_interrupt_enabled(0);
    block_storage_acknowledge_completion_interrupt();
}

void storage_interrupt_body(void)
{
    uint32_t cause;
    __asm__ volatile("csrr %0, mcause" : "=r"(cause));
    const int completionPending = block_storage_completion_interrupt_pending();
    if (completionPending)
    {
        block_storage_acknowledge_completion_interrupt();
    }
    if (cause != MACHINE_EXTERNAL_INTERRUPT_CAUSE || !completionPending)
    {
        unexpectedInterrupt = 1u;
        block_storage_set_completion_interrupt_enabled(0);
        return;
    }

    ++storageInterruptCount;
}

int main(void)
{
    if (!block_storage_is_present())
    {
        uart_puts("Block storage unavailable\n");
        return 1;
    }

    storageInterruptCount = 0u;
    unexpectedInterrupt = 0u;
    enable_storage_interrupts();

    if (!block_storage_start_read(0u, 1u, sector))
    {
        disable_storage_interrupts();
        uart_puts("Block storage interrupt read failed\n");
        return 1;
    }

    while (storageInterruptCount == 0u && unexpectedInterrupt == 0u)
    {
        __asm__ volatile("wfi" : : : "memory");
    }

    disable_storage_interrupts();
    if (unexpectedInterrupt != 0u || storageInterruptCount != 1u || !block_storage_read_succeeded() ||
        !matches_test_image())
    {
        uart_puts("Block storage interrupt mismatch\n");
        return 1;
    }

    uart_puts("Block storage interrupt OK\n");
    return 0;
}
