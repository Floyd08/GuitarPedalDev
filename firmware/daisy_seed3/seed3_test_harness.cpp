/**
 * A test harness. It listens on a serial port for a signal from a Robot script 
 * running on my desktop and then runs its tests and returns the output on that 
 * same serial port
 */
#include <cstdio>
#include <cstring>
#include "daisy_seed.h"
#include "plat_alloc.h"

using namespace daisy;	

extern "C" {

	// defined in test_dsp_tools.c
	int  test_dsp_tools_main(void);
	void test_dsp_tools_setUp(void);
	void test_dsp_tools_tearDown(void);
	// defined in test_fx_chain.c
	int  test_fx_chain_main(void);
	void test_fx_chain_setUp(void);
	void test_fx_chain_tearDown(void);
	// defined in test_one_pole.c
	int  test_one_pole_main(void);
	void test_one_pole_setUp(void);
	void test_one_pole_tearDown(void);
	// defined in test_biquad.c
	int  test_biquad_main(void);
	void test_biquad_setUp(void);
	void test_biquad_tearDown(void);
	// defined in effect_profiler.c
	int effect_profiler_main(void);

	// Unity calls these before and after every test: pass the call on to the current suite
	static void (*suite_setUp)(void) = nullptr;
	static void (*suite_tearDown)(void) = nullptr;
	void setUp(void)    { if (suite_setUp)    suite_setUp(); }
	void tearDown(void) { if (suite_tearDown) suite_tearDown(); }
}

static void reboot_to_bootloader(void);		// resets to the bootloader, and waits for new flash

DaisySeed chip;

volatile bool run_tests = false;			// set by the callback
volatile bool reboot_requested = false;		// set by the callback, acted on in main
volatile uint32_t rx_count = 0;

void usb_callback(uint8_t *buff, uint32_t *length) {

	rx_count++;
	if(buff && length && *length >= 3 && strncmp( (const char*)buff, "run", 3 ) == 0) {
		run_tests = true;
	}
	if(buff && length && *length >= 6 && strncmp((const char*)buff, "reboot", 6) == 0) {
		reboot_requested = true;
	}
}

int main(void) {

	chip.Init();
	chip.StartLog(true);
	setvbuf(stdout, NULL, _IONBF, 0);		// printf goes straight to _write: newlib would otherwise hold it back
	if (plat_alloc_init() != 0) {
		chip.PrintLine("plat_alloc_init failed");	// BIG allocations will all return NULL
	}

	chip.usb_handle.SetReceiveCallback(usb_callback, UsbHandle::UsbPeriph::FS_INTERNAL);

	chip.PrintLine("READY");								// signal the robot script we're ready to start the tests

	uint32_t now, last_print = 0;
	while(run_tests == false) {

		if (reboot_requested) {
			reboot_to_bootloader();
		}

		now = System::GetNow();          // milliseconds since power-up

		chip.SetLed((now & 1023) > 511);		// blink while it waits for a signal from the Robot script
		
		if(now - last_print >= 1000) {            // once a second
			chip.PrintLine("waiting, rx_count = %lu", (unsigned long)rx_count);
			last_print = now;
		}
	}
	chip.SetLed(true);										// set a solid LED to indicate testing has begun			

	int failures = 0;

	// dsp_tools test suite
	suite_setUp = test_dsp_tools_setUp;  
	suite_tearDown = test_dsp_tools_tearDown;
	failures += test_dsp_tools_main();

	// one_pole test suite
	suite_setUp = test_one_pole_setUp;
	suite_tearDown = test_one_pole_tearDown;
	failures += test_one_pole_main();

	// biquad test suite
	suite_setUp = test_biquad_setUp;
	suite_tearDown = test_biquad_tearDown;
	failures += test_biquad_main();

	// fx_chain test suite
	suite_setUp = test_fx_chain_setUp;
	suite_tearDown = test_fx_chain_tearDown;
	failures += test_fx_chain_main();

	// run the profiler
	failures += effect_profiler_main();

	chip.PrintLine("DONE %d", failures);

	System::Delay(100);															// pause before resetting, so the COM port doesn't close before the output is collected
	System::ResetToBootloader(System::BootloaderMode::DAISY_INFINITE_TIMEOUT);	// Wait for new firmware

	// just in case the reset to bootloader fails
	chip.PrintLine("RESET FAILED");
	while(1) {

		now = System::GetNow();          	// milliseconds since power-up
		chip.SetLed((now & 255) > 127);		// blink rapidly, so we can see on the chip the bootloader failed

		if (reboot_requested) {
			reboot_to_bootloader();
		}
	}	
}

static void reboot_to_bootloader(void) {
	chip.PrintLine("REBOOTING");
	System::Delay(100);															// let the line go out over USB
	System::ResetToBootloader(System::BootloaderMode::DAISY_INFINITE_TIMEOUT);
}