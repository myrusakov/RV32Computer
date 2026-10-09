#include <stdint.h>

#define UART_TXDATA ( *(volatile uint32_t *)0x10000000u )

static void uart_puts( const char * text )
{
    while ( *text != '\0' ) {
        UART_TXDATA = (uint8_t)*text;
        ++text;
    }
}

int main( void )
{
    uart_puts( "Hello from the RV32I guest!\n" );
    return 0;
}
