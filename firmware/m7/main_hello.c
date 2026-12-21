// main_hello.c: the first firmware. Prints one line, then waits forever.
#include "uart.h"

int main(void) {

	uart_init();
	uart_puts("hello from the M7\n");

	while (1) { }       // nowhere to return to on a microcontroller
}
