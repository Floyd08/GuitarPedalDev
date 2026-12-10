#include <math.h>
#define _USE_MATH_DEFINES

#include "unity.h"
#include "fx_chain.h"
#include "effect_registry.h"

#define TEST_SAMPLE_RATE	48000
#define TEST_BUFFER_SIZE	128
#define TEST_BUFFERS		375			// one second of audio at 48 kHz, 128 frames per buffer

static fx_chain chain;

void test_default_config_builds(void);
void test_default_config_modules_are_complete(void);
void test_default_config_processes_finite_audio(void);
void test_free_then_rebuild(void);

void setUp(void) {
	fx_chain_init(&chain);
}

void tearDown(void) {
	fx_chain_free(&chain);
}

int main(void) {

	UNITY_BEGIN();

	RUN_TEST(test_default_config_builds);
	RUN_TEST(test_default_config_modules_are_complete);
	RUN_TEST(test_default_config_processes_finite_audio);
	RUN_TEST(test_free_then_rebuild);

	return UNITY_END();
}

// The default configuration builds, and puts at least one effect in the chain, without overflowing it
void test_default_config_builds(void) {

	int err = build_dflt_signal_config(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE);

	TEST_ASSERT_EQUAL_INT_MESSAGE(0, err, "build_dflt_signal_config failed");
	TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, fx_chain_get_count(&chain), "the default chain is empty");
	TEST_ASSERT_LESS_OR_EQUAL_INT_MESSAGE(MAX_EFFECTS, fx_chain_get_count(&chain), "more modules than the chain can hold");
}

// Every module has an engine and a process function: the chain can call each one safely
void test_default_config_modules_are_complete(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE));

	for (int i = 0; i < fx_chain_get_count(&chain); i++) {

		fx_module* module = fx_chain_get_module(&chain, i);
		TEST_ASSERT_NOT_NULL_MESSAGE(module, "fx_chain_get_module returned NULL for a valid index");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->engine, "a module has no engine");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->process_func, "a module has no process function");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->engine->name, "an engine has no name");
	}
}

// With every effect switched on, a second of a sine through the whole chain stays finite.
// This runs every default effect's real processing, and under the sanitizer job it also checks
// each one for memory errors and, through tearDown, for leaks.
void test_default_config_processes_finite_audio(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE));

	for (int i = 0; i < fx_chain_get_count(&chain); i++) {
		fx_chain_get_module(&chain, i)->engine->bypass = ON;		// engines start switched off
	}

	float in_buf[TEST_BUFFER_SIZE];
	float out_buf[TEST_BUFFER_SIZE];
	double phase = 0.0;
	const double step = 2.0 * M_PI * 647.0 / TEST_SAMPLE_RATE;	// the same tone as the measurement tests

	for (int b = 0; b < TEST_BUFFERS; b++) {

		for (int n = 0; n < TEST_BUFFER_SIZE; n++) {
			in_buf[n] = (float)(0.4 * sin(phase));					// about -8 dBFS, like the test signals
			phase += step;
		}

		process_fx_chain(&chain, in_buf, out_buf, TEST_BUFFER_SIZE);

		for (int n = 0; n < TEST_BUFFER_SIZE; n++) {
			if (!isfinite(out_buf[n])) {
				TEST_FAIL_MESSAGE("the default chain produced a NaN or infinite sample");
			}
		}
	}
}

// After fx_chain_free the chain is empty, and a second build into it works: nothing was left behind
// that a rebuild trips over, such as a stale count or a double free
void test_free_then_rebuild(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE));
	int first_count = fx_chain_get_count(&chain);

	fx_chain_free(&chain);
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, fx_chain_get_count(&chain), "fx_chain_free left modules in the chain");

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE));
	TEST_ASSERT_EQUAL_INT_MESSAGE(first_count, fx_chain_get_count(&chain), "a rebuild gave a different chain");
}