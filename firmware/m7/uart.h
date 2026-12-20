// uart.h: text output over USART3 on the STM32H7
#ifndef UART_H
#define UART_H

void uart_init(void);                // call once, before anything is printed
void uart_putc(char c);              // send one character
void uart_puts(const char* s);       // send a string, as it is (no newline added)

#endif
