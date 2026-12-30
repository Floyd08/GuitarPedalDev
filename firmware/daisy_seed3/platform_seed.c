// platform.h for the Daisy Seed: just the clocks. The rest of platform.h (threads, UDP sockets)
// has no meaning on the board, so it's left out on purpose: if anything in the Seed image ever
// calls one of those, the link fails and names it, rather than a stub quietly doing nothing.
//
// Time comes from the Cortex-M7's cycle counter (DWT CYCCNT), which counts CPU clock cycles. It's
// plain C, so this file needs nothing from libDaisy's C++ API: only the CMSIS headers, which the
// Seed's Makefile already has on its include path.
//
// The counter is 32 bits, so at 480 MHz it wraps about every 8.9 seconds. plat_now_us() extends
// it to 64 bits by noticing each wrap, which works as long as it's called at least once every
// 8.9 seconds: true for the profiler, which reads the clock around every batch. It isn't safe to
// call from an interrupt and the main loop at once.

#include <stdint.h>
#include "stm32h7xx.h"		// CMSIS: DWT, CoreDebug and SystemCoreClock
#include "platform.h"

static int		counter_started = 0;
static uint32_t	last_count = 0;			// CYCCNT at the previous call
static uint64_t	wrapped_cycles = 0;		// cycles counted before the counter's last wrap

// Switches the cycle counter on. It's off after reset, and libDaisy doesn't use it.
static void start_cycle_counter(void) {

	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;		// enable the debug and trace blocks, DWT among them
	DWT->LAR = 0xC5ACCE55;								// unlock DWT's registers (the M7 locks them after reset)
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;				// start counting
	counter_started = 1;
}

uint64_t plat_now_us(void) {

	if (!counter_started) {
		start_cycle_counter();
	}

	uint32_t count = DWT->CYCCNT;
	if (count < last_count) {
		wrapped_cycles += (uint64_t)1 << 32;			// the counter wrapped since the last call
	}
	last_count = count;

	// SystemCoreClock is the CPU clock in Hz, kept up to date by the HAL when libDaisy sets the clocks
	uint64_t cycles = wrapped_cycles + count;
	return cycles / (SystemCoreClock / 1000000u);
}

uint32_t plat_now_ms(void) {

	return (uint32_t)(plat_now_us() / 1000u);
}

void plat_sleep_ms(int ms) {

	// A busy wait: there's no operating system to hand the time to
	uint64_t end = plat_now_us() + (uint64_t)ms * 1000u;
	while (plat_now_us() < end) {
	}
}
