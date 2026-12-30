#define _USE_MATH_DEFINES
#include <math.h>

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
void test_every_effect_processes_finite_audio(void);
void test_chain_follows_ordered_effects(void);
void test_remove_and_readd_keeps_engine(void);
void test_unknown_names_are_rejected(void);
void test_free_then_init_again(void);

#ifdef EXTERNAL_TEST_MAIN
#define setUp		test_fx_chain_setUp
#define tearDown	test_fx_chain_tearDown
#endif

void setUp(void) {
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, fx_chain_init(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE), "fx_chain_init failed");
}

void tearDown(void) {
	fx_chain_free(&chain);
}

#ifdef EXTERNAL_TEST_MAIN
int test_fx_chain_main(void)       // on the Seed3: called by main in the test harness
#else
int main(void)                      // on desktop: we run the good old main
#endif  
{

	UNITY_BEGIN();

	RUN_TEST(test_default_config_builds);
	RUN_TEST(test_default_config_modules_are_complete);
	RUN_TEST(test_default_config_processes_finite_audio);
	RUN_TEST(test_every_effect_processes_finite_audio);
	RUN_TEST(test_chain_follows_ordered_effects);
	RUN_TEST(test_remove_and_readd_keeps_engine);
	RUN_TEST(test_unknown_names_are_rejected);
	RUN_TEST(test_free_then_init_again);

	return UNITY_END();
}

// Switches on every engine's processing, then runs a second of a sine through the chain and checks
// every output sample is finite
static void run_sine_through_chain(void) {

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
				TEST_FAIL_MESSAGE("the chain produced a NaN or infinite sample");
			}
		}
	}
}

// The default configuration builds, with exactly the effects dflt_signal_config lists
void test_default_config_builds(void) {

	TEST_ASSERT_EQUAL_INT_MESSAGE(0, build_dflt_signal_config(&chain), "build_dflt_signal_config failed");
	TEST_ASSERT_EQUAL_INT_MESSAGE(dflt_num_effects, fx_chain_get_count(&chain), "the default chain has the wrong number of effects");
}

// Every module has an engine and a process function: the chain can call each one safely
void test_default_config_modules_are_complete(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));

	for (int i = 0; i < fx_chain_get_count(&chain); i++) {

		fx_module* module = fx_chain_get_module(&chain, i);
		TEST_ASSERT_NOT_NULL_MESSAGE(module, "fx_chain_get_module returned NULL for a valid index");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->engine, "a module has no engine");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->process_func, "a module has no process function");
		TEST_ASSERT_NOT_NULL_MESSAGE(module->engine->name, "an engine has no name");
	}
}

// A second of a sine through the default chain stays finite
void test_default_config_processes_finite_audio(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));
	run_sine_through_chain();
}

// The same with every effect in ordered_effects switched on, so every effect's real processing runs
void test_every_effect_processes_finite_audio(void) {

	for (int i = 0; i < CHAIN_SLOTS; i++) {
		TEST_ASSERT_EQUAL_INT(0, add_fx(ordered_effects[i]));
	}
	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
	TEST_ASSERT_EQUAL_INT(CHAIN_SLOTS, fx_chain_get_count(&chain));

	run_sine_through_chain();
}

// Whatever order effects are added in, and however often, the chain follows ordered_effects,
// with each effect in it once
void test_chain_follows_ordered_effects(void) {

	// Learn each effect's engine by switching it on alone
	effects_engine* engine_for_slot[CHAIN_SLOTS];
	for (int i = 0; i < CHAIN_SLOTS; i++) {

		TEST_ASSERT_EQUAL_INT(0, add_fx(ordered_effects[i]));
		TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
		TEST_ASSERT_EQUAL_INT(1, fx_chain_get_count(&chain));
		engine_for_slot[i] = fx_chain_get_module(&chain, 0)->engine;
		TEST_ASSERT_EQUAL_INT(0, remove_fx(ordered_effects[i]));
	}

	// Add every effect in reverse order, and some twice
	for (int i = CHAIN_SLOTS - 1; i >= 0; i--) {

		TEST_ASSERT_EQUAL_INT(0, add_fx(ordered_effects[i]));
		if (i % 3 == 0) {
			TEST_ASSERT_EQUAL_INT(0, add_fx(ordered_effects[i]));
		}
	}
	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));			// rebuilding again must not duplicate anything

	TEST_ASSERT_EQUAL_INT_MESSAGE(CHAIN_SLOTS, fx_chain_get_count(&chain), "an effect is missing or appears twice");
	for (int i = 0; i < CHAIN_SLOTS; i++) {
		TEST_ASSERT_EQUAL_PTR_MESSAGE(engine_for_slot[i], fx_chain_get_module(&chain, i)->engine, "the chain is out of order");
	}
}

// Removing an effect takes it out of the chain; adding it again brings back the same engine,
// with its settings
void test_remove_and_readd_keeps_engine(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));
	int full_count = fx_chain_get_count(&chain);
	effects_engine* first = fx_chain_get_module(&chain, 0)->engine;		// the compressor

	TEST_ASSERT_EQUAL_INT(0, remove_fx(dflt_signal_config[0]));
	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
	TEST_ASSERT_EQUAL_INT(full_count - 1, fx_chain_get_count(&chain));
	for (int i = 0; i < fx_chain_get_count(&chain); i++) {
		TEST_ASSERT_TRUE_MESSAGE(fx_chain_get_module(&chain, i)->engine != first, "a removed effect is still in the chain");
	}

	TEST_ASSERT_EQUAL_INT(0, add_fx(dflt_signal_config[0]));
	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
	TEST_ASSERT_EQUAL_INT(full_count, fx_chain_get_count(&chain));
	TEST_ASSERT_EQUAL_PTR_MESSAGE(first, fx_chain_get_module(&chain, 0)->engine, "re-adding an effect made a new engine");
}

// Names that aren't in ordered_effects are refused, and change nothing
void test_unknown_names_are_rejected(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));
	int count = fx_chain_get_count(&chain);

	TEST_ASSERT_EQUAL_INT(1, add_fx("wah"));
	TEST_ASSERT_EQUAL_INT(1, remove_fx("wah"));
	TEST_ASSERT_EQUAL_INT(1, add_fx(NULL));
	TEST_ASSERT_EQUAL_INT(1, remove_fx(NULL));
	TEST_ASSERT_EQUAL_INT(1, add_fx("amp_model"));				// in the registry, but not in ordered_effects

	TEST_ASSERT_EQUAL_INT(0, rebuild_fxchain(&chain));
	TEST_ASSERT_EQUAL_INT(count, fx_chain_get_count(&chain));
}

// After fx_chain_free the chain is empty, and fx_chain_init can set everything up again
void test_free_then_init_again(void) {

	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));
	int first_count = fx_chain_get_count(&chain);

	fx_chain_free(&chain);
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, fx_chain_get_count(&chain), "fx_chain_free left modules in the chain");

	TEST_ASSERT_EQUAL_INT(0, fx_chain_init(&chain, TEST_SAMPLE_RATE, TEST_BUFFER_SIZE));
	TEST_ASSERT_EQUAL_INT_MESSAGE(0, fx_chain_get_count(&chain), "a fresh init should start with every effect off");
	TEST_ASSERT_EQUAL_INT(0, build_dflt_signal_config(&chain));
	TEST_ASSERT_EQUAL_INT_MESSAGE(first_count, fx_chain_get_count(&chain), "a second set-up gave a different chain");
}