// startup.c: vector table and reset handler for the STM32H7 (Cortex-M7)
//
// When the M7 comes out of reset, the hardware reads two words from the start of
// the vector table: word 0 becomes the stack pointer, word 1 is where it starts
// running. Everything else in C (initialised globals, zeroed globals, the FPU)
// is set up by Reset_Handler before main runs.

#include <stdint.h>

// These are defined by the linker script, not here. Only their ADDRESSES mean
// anything: &_sdata is where .data starts in RAM, and so on.
extern uint32_t _estack;            // top of the stack (the end of DTCM)
extern uint32_t _sidata;            // where .data's starting values are stored in flash
extern uint32_t _sdata, _edata;     // start and end of .data in RAM
extern uint32_t _sbss, _ebss;       // start and end of .bss in RAM

int main(void);

void Reset_Handler(void);
void Default_Handler(void);

// The M7's fault and system exceptions. "weak, alias" means: if no other file
// defines a function with this name, use Default_Handler instead. A test can
// later define its own HardFault_Handler without touching this file.
void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));

typedef void (*vector_fn)(void);

// The vector table. section(".isr_vector") lets the linker script put it first
// in flash; "used" stops the compiler dropping it, since no code refers to it.
// The order is fixed by the Cortex-M architecture. The chip's own interrupts
// (UARTs, timers, DMA...) would follow SysTick; none are used yet.
__attribute__((section(".isr_vector"), used))
const vector_fn vector_table[] = {
	(vector_fn)&_estack,        //  0: initial stack pointer (an address, not a function)
	Reset_Handler,              //  1: where execution starts
	NMI_Handler,                //  2
	HardFault_Handler,          //  3
	MemManage_Handler,          //  4
	BusFault_Handler,           //  5
	UsageFault_Handler,         //  6
	0, 0, 0, 0,                 //  7-10: reserved
	SVC_Handler,                // 11
	DebugMon_Handler,           // 12
	0,                          // 13: reserved
	PendSV_Handler,             // 14
	SysTick_Handler,            // 15
};

void Reset_Handler(void) {

	// 1. Turn on the FPU: full access to coprocessors 10 and 11, which are bits
	//    20-23 of CPACR. This must happen before any float instruction runs.
	volatile uint32_t* const CPACR = (volatile uint32_t*)0xE000ED88;
	*CPACR |= (0xFu << 20);
	__asm__ volatile ("dsb\n\tisb");    // wait until the change has taken effect

	// 2. Copy the starting values of initialised globals from flash into RAM
	uint32_t* src = &_sidata;
	for (uint32_t* dst = &_sdata; dst < &_edata; ) {
		*dst++ = *src++;
	}

	// 3. Zero the globals that have no starting value
	for (uint32_t* dst = &_sbss; dst < &_ebss; ) {
		*dst++ = 0;
	}

	main();

	// main should never return on a microcontroller: there's nothing to return to
	while (1) { }
}

// Any exception without its own handler ends up here. Looping forever keeps the
// fault visible: in Renode or a debugger, the PC sits in this function.
void Default_Handler(void) {
	while (1) { }
}