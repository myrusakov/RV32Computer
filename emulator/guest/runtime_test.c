#include <stdint.h>

#define UART_TXDATA (*(volatile uint32_t*)0x10000000u)

static void uart_puts(const char* text)
{
    while (*text != '\0')
    {
        UART_TXDATA = (uint8_t)*text;
        ++text;
    }
}

int main(void)
{
    volatile uint32_t unsignedLeft = 0xffffffffu;
    volatile uint32_t unsignedRight = 2u;
    volatile int32_t signedLeft = -12345;
    volatile int32_t signedRight = 6789;

    const uint32_t unsignedProduct = unsignedLeft * unsignedRight;
    const int32_t signedProduct = signedLeft * signedRight;

    if (unsignedProduct != 0xfffffffeu || signedProduct != -83810205)
    {
        uart_puts("RV32I runtime multiplication FAILED\n");
        return 1;
    }

    uart_puts("RV32I runtime multiplication OK\n");
    return 0;
}
