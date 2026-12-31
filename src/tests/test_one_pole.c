#include <math.h>
#include <stddef.h>
#include "unity.h"
#include "one_pole.h"
#include "plat_alloc.h"

#define TEST_PI 3.14159265358979323846

#define SAMPLE_RATE 48000
#define NYQUIST (SAMPLE_RATE / 2.0f)
#define CUTOFF 1000.0f
#define SHELF_DB 12.0f

// Loose enough to pass whether the coefficients are computed in float or double
#define GAIN_TOL 1e-4f
#define PHASE_TOL_DEG 0.01f
#define SAMPLE_TOL 1e-6f

// Long enough for the impulse response of every filter measured here to decay to nothing
#define IMPULSE_LEN 2048

#ifdef EXTERNAL_TEST_MAIN
#define setUp		test_one_pole_setUp		// on the Seed the harness owns setUp/tearDown,
#define tearDown	test_one_pole_tearDown	// and calls this suite's through these names
#endif

void setUp(void) {}
void tearDown(void) {}

void op_test_new_rejects_invalid_frequency(void);
void op_test_new_clears_state(void);
void op_test_lowpass_response(void);
void op_test_highpass_response(void);
void op_test_allpass_response(void);
void op_test_lowshelf_response(void);
void op_test_highshelf_response(void);
void op_test_shelves_flat_at_zero_gain(void);
void op_test_unknown_type_passthrough(void);
void op_test_stable_across_cutoffs(void);
void op_test_process_impulse(void);
void op_test_process_null_returns_input(void);
void op_test_update_matches_new(void);
void op_test_update_preserves_state(void);
void op_test_update_rejects_invalid_frequency(void);

#ifdef EXTERNAL_TEST_MAIN
int test_one_pole_main(void)            // on the Seed3: called by the harness, which set up plat_alloc
{
#else
int main(void)                          // on desktop
{
	if (plat_alloc_init() != 0){
		return 1;
	}
#endif

	UNITY_BEGIN();

	RUN_TEST(op_test_new_rejects_invalid_frequency);
	RUN_TEST(op_test_new_clears_state);
	RUN_TEST(op_test_lowpass_response);
	RUN_TEST(op_test_highpass_response);
	RUN_TEST(op_test_allpass_response);
	RUN_TEST(op_test_lowshelf_response);
	RUN_TEST(op_test_highshelf_response);
	RUN_TEST(op_test_shelves_flat_at_zero_gain);
	RUN_TEST(op_test_unknown_type_passthrough);
	RUN_TEST(op_test_stable_across_cutoffs);
	RUN_TEST(op_test_process_impulse);
	RUN_TEST(op_test_process_null_returns_input);
	RUN_TEST(op_test_update_matches_new);
	RUN_TEST(op_test_update_preserves_state);
	RUN_TEST(op_test_update_rejects_invalid_frequency);

	return UNITY_END();
}

// ---------- helpers ----------

static const float invalid_frequencies[] = { 0.0f, -100.0f, NYQUIST, NYQUIST + 1000.0f };
#define NUM_INVALID (sizeof(invalid_frequencies) / sizeof(invalid_frequencies[0]))

static float db_to_gain(float db) {

	return (float)pow(10.0, db / 20.0);
}

// Runs an impulse through op_process and evaluates the DFT of the output at one frequency.
// Clears the filter's state first, so one filter can be measured several times.
static void measure_response(onepole* op, float frequency, float* gain, float* phase_deg) {

	double w = 2.0 * TEST_PI * frequency / SAMPLE_RATE;
	double re = 0.0, im = 0.0;

	op->prev_input = 0.0f;
	op->prev_output = 0.0f;

	for (int n = 0; n < IMPULSE_LEN; n++){

		double y = op_process(op, n == 0 ? 1.0f : 0.0f);
		re += y * cos(w * n);
		im -= y * sin(w * n);
	}

	*gain = (float)sqrt(re * re + im * im);
	if (phase_deg != NULL){
		*phase_deg = (float)(atan2(im, re) * 180.0 / TEST_PI);
	}
}

// Builds a filter and checks its gain at DC, at the cutoff and at Nyquist
static void check_response(int filter_type, float dbGain, float expected_dc, float expected_cutoff, float expected_nyquist) {

	float dc, cutoff, nyquist;

	onepole* op = op_new(filter_type, CUTOFF, dbGain, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");

	measure_response(op, 0.0f, &dc, NULL);
	measure_response(op, CUTOFF, &cutoff, NULL);
	measure_response(op, NYQUIST, &nyquist, NULL);
	op_destroy(op);

	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(GAIN_TOL, expected_dc, dc, "gain at DC");
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(GAIN_TOL, expected_cutoff, cutoff, "gain at cutoff");
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(GAIN_TOL, expected_nyquist, nyquist, "gain at Nyquist");
}

// Checks that a filter's output is the same as its input
static void check_passthrough(int filter_type, float dbGain) {

	const float input[] = { 1.0f, -0.5f, 0.25f, 0.0f, 0.75f, -1.0f };

	onepole* op = op_new(filter_type, CUTOFF, dbGain, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");

	for (size_t i = 0; i < sizeof(input) / sizeof(input[0]); i++){

		TEST_ASSERT_FLOAT_WITHIN_MESSAGE(SAMPLE_TOL, input[i], op_process(op, input[i]), "output differs from input");
	}
	op_destroy(op);
}

// ---------- creation ----------

void op_test_new_rejects_invalid_frequency(void) {

	for (size_t i = 0; i < NUM_INVALID; i++){

		onepole* op = op_new(OP_LOWPASS, invalid_frequencies[i], 0.0f, SAMPLE_RATE);
		TEST_ASSERT_NULL_MESSAGE(op, "invalid frequency accepted");
	}
}

void op_test_new_clears_state(void) {

	onepole* op = op_new(OP_LOWPASS, CUTOFF, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, op->prev_input, "prev_input not cleared");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, op->prev_output, "prev_output not cleared");
	op_destroy(op);
}

// ---------- frequency response ----------

void op_test_lowpass_response(void) {

	check_response(OP_LOWPASS, 0.0f, 1.0f, (float)sqrt(0.5), 0.0f);
}

void op_test_highpass_response(void) {

	check_response(OP_HIGHPASS, 0.0f, 0.0f, (float)sqrt(0.5), 1.0f);
}

void op_test_allpass_response(void) {

	float gain, phase;

	check_response(OP_ALLPASS, 0.0f, 1.0f, 1.0f, 1.0f);

	onepole* op = op_new(OP_ALLPASS, CUTOFF, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");
	measure_response(op, CUTOFF, &gain, &phase);
	op_destroy(op);

	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(PHASE_TOL_DEG, -90.0f, phase, "phase at cutoff");
}

void op_test_lowshelf_response(void) {

	check_response(OP_LOWSHELF, SHELF_DB, db_to_gain(SHELF_DB), db_to_gain(SHELF_DB / 2.0f), 1.0f);
	check_response(OP_LOWSHELF, -SHELF_DB, db_to_gain(-SHELF_DB), db_to_gain(-SHELF_DB / 2.0f), 1.0f);
}

void op_test_highshelf_response(void) {

	check_response(OP_HIGHSHELF, SHELF_DB, 1.0f, db_to_gain(SHELF_DB / 2.0f), db_to_gain(SHELF_DB));
	check_response(OP_HIGHSHELF, -SHELF_DB, 1.0f, db_to_gain(-SHELF_DB / 2.0f), db_to_gain(-SHELF_DB));
}

// ---------- special cases ----------

void op_test_shelves_flat_at_zero_gain(void) {

	check_passthrough(OP_LOWSHELF, 0.0f);
	check_passthrough(OP_HIGHSHELF, 0.0f);
}

void op_test_unknown_type_passthrough(void) {

	check_passthrough(-1, 0.0f);
	check_passthrough(OP_HIGHSHELF + 1, 0.0f);
}

void op_test_stable_across_cutoffs(void) {

	const float cutoffs[] = { 20.0f, 1000.0f, 12000.0f, 0.49f * SAMPLE_RATE };
	const float gains[] = { -SHELF_DB, SHELF_DB };

	for (int type = OP_LOWPASS; type <= OP_HIGHSHELF; type++){
		for (size_t i = 0; i < sizeof(cutoffs) / sizeof(cutoffs[0]); i++){
			for (size_t j = 0; j < sizeof(gains) / sizeof(gains[0]); j++){

				onepole* op = op_new(type, cutoffs[i], gains[j], SAMPLE_RATE);
				TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");
				TEST_ASSERT_TRUE_MESSAGE(fabsf(op->a1) < 1.0f, op->type);	// the pole is at -a1
				op_destroy(op);
			}
		}
	}
}

// ---------- processing ----------

void op_test_process_impulse(void) {

	onepole* op = op_new(OP_LOWPASS, CUTOFF, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");

	// Easy coefficients, so the expected output can be worked out by hand from
	// y[n] = b0*x[n] + b1*x[n-1] - a1*y[n-1]
	op->b0 = 0.5f;
	op->b1 = 0.25f;
	op->a1 = -0.5f;

	const float input[] = { 1.0f, 0.0f, 0.0f, 0.0f };
	const float expected[] = { 0.5f, 0.5f, 0.25f, 0.125f };

	for (int i = 0; i < 4; i++){

		float output = op_process(op, input[i]);
		TEST_ASSERT_FLOAT_WITHIN_MESSAGE(SAMPLE_TOL, expected[i], output, "impulse response");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(input[i], op->prev_input, "prev_input not stored");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(output, op->prev_output, "prev_output not stored");
	}
	op_destroy(op);
}

void op_test_process_null_returns_input(void) {

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.5f, op_process(NULL, 0.5f), "null filter should return its input");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(-0.25f, op_process(NULL, -0.25f), "null filter should return its input");
}

// ---------- updating ----------

void op_test_update_matches_new(void) {

	for (int type = OP_LOWPASS; type <= OP_HIGHSHELF; type++){

		// Start from a different type, frequency and gain, so every setting has to change
		int start_type = (type == OP_LOWPASS) ? OP_HIGHPASS : OP_LOWPASS;
		onepole* updated = op_new(start_type, 200.0f, 0.0f, SAMPLE_RATE);
		onepole* fresh = op_new(type, 5000.0f, 6.0f, SAMPLE_RATE);
		TEST_ASSERT_NOT_NULL_MESSAGE(updated, "op_new failed");
		TEST_ASSERT_NOT_NULL_MESSAGE(fresh, "op_new failed");

		TEST_ASSERT_EQUAL_PTR_MESSAGE(updated, op_update(updated, type, 5000.0f, 6.0f, SAMPLE_RATE), "op_update should return the same filter");

		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->b0, updated->b0, "b0");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->b1, updated->b1, "b1");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->a1, updated->a1, "a1");
		TEST_ASSERT_EQUAL_STRING_MESSAGE(fresh->type, updated->type, "type");

		op_destroy(updated);
		op_destroy(fresh);
	}
}

void op_test_update_preserves_state(void) {

	onepole* op = op_new(OP_LOWPASS, CUTOFF, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");

	op_process(op, 1.0f);
	float expected_output = op_process(op, 0.5f);
	TEST_ASSERT_TRUE_MESSAGE(expected_output != 0.0f, "state should be non-zero before the update");

	op_update(op, OP_HIGHPASS, 5000.0f, 0.0f, SAMPLE_RATE);

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.5f, op->prev_input, "prev_input changed");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(expected_output, op->prev_output, "prev_output changed");
	op_destroy(op);
}

void op_test_update_rejects_invalid_frequency(void) {

	onepole* op = op_new(OP_LOWPASS, CUTOFF, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(op, "op_new failed");
	op_process(op, 1.0f);
	onepole before = *op;

	for (size_t i = 0; i < NUM_INVALID; i++){

		TEST_ASSERT_NULL_MESSAGE(op_update(op, OP_HIGHPASS, invalid_frequencies[i], 0.0f, SAMPLE_RATE), "invalid frequency accepted");

		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.b0, op->b0, "b0 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.b1, op->b1, "b1 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.a1, op->a1, "a1 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.prev_input, op->prev_input, "prev_input changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.prev_output, op->prev_output, "prev_output changed");
		TEST_ASSERT_EQUAL_STRING_MESSAGE(before.type, op->type, "type changed");
	}
	op_destroy(op);
}
