// uart.c: text output over USART3 on the STM32H7
//
// A peripheral is controlled through registers: 32-bit words at fixed addresses.
// Writing to one changes what the hardware does; reading one tells you its state.
// The addresses and bit numbers here are from ST's reference manual, RM0433.

#include <stdint.h>
#include <sys/stat.h>
#include "uart.h"

// A register is a fixed address that we read and write as a 32-bit number.
// volatile tells the compiler that every read and write really must happen, in
// order: the hardware can change the value at any time, and writes have effects.
#define REG32(addr)     (*(volatile uint32_t*)(addr))

// RCC (reset and clock control): switches each peripheral's clock on or off
#define RCC_BASE        0x58024400u
#define RCC_APB1LENR    REG32(RCC_BASE + 0xE8)    // clock enables, APB1 bus (low half)
#define RCC_USART3EN    (1u << 18)

// USART3
#define USART3_BASE     0x40004800u
#define USART3_CR1      REG32(USART3_BASE + 0x00) // control register 1
#define USART3_BRR      REG32(USART3_BASE + 0x0C) // baud rate
#define USART3_ISR      REG32(USART3_BASE + 0x1C) // status flags
#define USART3_TDR      REG32(USART3_BASE + 0x28) // transmit data

#define USART_CR1_UE    (1u << 0)                 // USART enable
#define USART_CR1_TE    (1u << 3)                 // transmitter enable
#define USART_ISR_TXE   (1u << 7)                 // transmit data register empty

// After reset, USART3 runs from a 64 MHz clock (the HSI oscillator).
// BRR = clock / baud rate, rounded to the nearest whole number: 64 MHz / 115200 = 556.
#define UART_CLOCK_HZ   64000000u
#define UART_BAUD       115200u

void uart_init(void) {

	// 1. Turn on USART3's clock. Until then, its registers ignore writes.
	RCC_APB1LENR |= RCC_USART3EN;
	(void)RCC_APB1LENR;     // read it back: gives the clock time to start before we use USART3

	// 2. Set the baud rate. Renode ignores it, but a real chip and terminal need it.
	USART3_BRR = (UART_CLOCK_HZ + UART_BAUD / 2) / UART_BAUD;

	// 3. Enable the transmitter, then the USART itself
	USART3_CR1 = USART_CR1_TE;
	USART3_CR1 |= USART_CR1_UE;
}

void uart_putc(char c) {

	// Wait until the previous character has moved on, then hand over this one
	while ((USART3_ISR & USART_ISR_TXE) == 0) { }
	USART3_TDR = (uint8_t)c;
}

void uart_puts(const char* s) {

	while (*s != '\0') {
		if (*s == '\n') {
			uart_putc('\r');    // terminals expect "\r\n" to start a new line
		}
		uart_putc(*s++);
	}
}

// ---- Hooks for the C library (newlib) ----
// These replace the do-nothing versions from nosys.specs, so that printf, puts
// and putchar come out on the UART. A program that only uses printf (such as a
// Unity test) never calls uart_init itself, so _write does it the first time.

// printf, puts and putchar all end up calling _write to deliver their text
int _write(int fd, const char* buf, int len) {

	static int uart_ready = 0;
	if (!uart_ready) {
		uart_init();
		uart_ready = 1;
	}

	(void)fd;               // stdout and stderr both go to the UART
	for (int i = 0; i < len; i++) {
		if (buf[i] == '\n') {
			uart_putc('\r');
		}
		uart_putc(buf[i]);
	}
	return len;
}

// The C library asks these two whether stdout is a terminal. Answering yes makes
// it send each line as soon as it ends, like a terminal does. Otherwise it would
// collect about 1 KB before sending anything, and lose whatever is still waiting
// if the program crashes or never exits.
int _fstat(int fd, struct stat* st) {

	(void)fd;
	st->st_mode = S_IFCHR;  // a character device: a terminal or a serial port
	return 0;
}

int _isatty(int fd) {

	(void)fd;
	return 1;
}
