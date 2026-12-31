#include <math.h>
#include <stddef.h>
#include "unity.h"
#include "Biquad.h"
#include "plat_alloc.h"

#define TEST_PI 3.14159265358979323846

#define SAMPLE_RATE 48000
#define NYQUIST (SAMPLE_RATE / 2.0f)
#define CUTOFF 1000.0f
#define TEST_Q 2.0f
#define TEST_DB 12.0f

// Loose enough to pass whether the coefficients are computed in float or double
#define GAIN_TOL 1e-3f
#define PHASE_TOL_DEG 0.1f
#define SAMPLE_TOL 1e-5f

// Long enough for the impulse response of every filter measured here to decay to nothing
#define IMPULSE_LEN 4096

#ifdef EXTERNAL_TEST_MAIN
#define setUp		test_biquad_setUp			// on the Seed the harness owns setUp/tearDown,
#define tearDown	test_biquad_tearDown		// and calls this suite's through these names
#endif

void setUp(void) {}
void tearDown(void) {}

void bq_test_new_clears_state(void);
void bq_test_lowpass_response(void);
void bq_test_highpass_response(void);
void bq_test_bandpass_response(void);
void bq_test_notch_response(void);
void bq_test_peak_response(void);
void bq_test_lowshelf_response(void);
void bq_test_highshelf_response(void);
void bq_test_allpass_response(void);
void bq_test_flat_at_zero_gain(void);
void bq_test_stable_across_settings(void);
void bq_test_process_impulse(void);
void bq_test_update_matches_new(void);
void bq_test_update_preserves_state(void);
void bq_test_update_null_is_safe(void);
void bq_test_process_null_returns_input(void);
void bq_test_unknown_type_passthrough(void);
void bq_test_new_rejects_invalid_settings(void);
void bq_test_update_rejects_invalid_settings(void);
void bq_test_shelves_accept_any_q(void);

#ifdef EXTERNAL_TEST_MAIN
int test_biquad_main(void)            // on the Seed3: called by the harness, which set up plat_alloc
{
#else
int main(void)                          // on desktop
{
	if (plat_alloc_init() != 0){
		return 1;
	}
#endif

	UNITY_BEGIN();

	RUN_TEST(bq_test_new_clears_state);
	RUN_TEST(bq_test_lowpass_response);
	RUN_TEST(bq_test_highpass_response);
	RUN_TEST(bq_test_bandpass_response);
	RUN_TEST(bq_test_notch_response);
	RUN_TEST(bq_test_peak_response);
	RUN_TEST(bq_test_lowshelf_response);
	RUN_TEST(bq_test_highshelf_response);
	RUN_TEST(bq_test_allpass_response);
	RUN_TEST(bq_test_flat_at_zero_gain);
	RUN_TEST(bq_test_stable_across_settings);
	RUN_TEST(bq_test_process_impulse);
	RUN_TEST(bq_test_update_matches_new);
	RUN_TEST(bq_test_update_preserves_state);
	RUN_TEST(bq_test_update_null_is_safe);
	RUN_TEST(bq_test_process_null_returns_input);
	RUN_TEST(bq_test_unknown_type_passthrough);
	RUN_TEST(bq_test_new_rejects_invalid_settings);
	RUN_TEST(bq_test_update_rejects_invalid_settings);
	RUN_TEST(bq_test_shelves_accept_any_q);

	return UNITY_END();
}

// ---------- helpers ----------

typedef struct {
	float frequency;
	float q;
} bad_setting;

static const bad_setting invalid_settings[] = {
	{ 0.0f, TEST_Q }, { -100.0f, TEST_Q }, { NYQUIST, TEST_Q }, { NYQUIST + 1000.0f, TEST_Q },
	{ CUTOFF, 0.0f }, { CUTOFF, -1.0f }
};
#define NUM_INVALID (sizeof(invalid_settings) / sizeof(invalid_settings[0]))

static float db_to_gain(float db) {

	return (float)pow(10.0, db / 20.0);
}

// The digital frequency that the bilinear transform maps to `ratio` times the cutoff in the
// analog prototype. A ratio of 1 is the cutoff itself.
static float warped_frequency(double ratio) {

	return (float)(atan(ratio * tan(TEST_PI * CUTOFF / SAMPLE_RATE)) * SAMPLE_RATE / TEST_PI);
}

// The edges of the band that Q sets: a bandpass or notch is 3 dB down at both of them
static float lower_edge(double q) {

	return warped_frequency((sqrt(1.0 + 4.0 * q * q) - 1.0) / (2.0 * q));
}

static float upper_edge(double q) {

	return warped_frequency((sqrt(1.0 + 4.0 * q * q) + 1.0) / (2.0 * q));
}

// Gain of the analog low shelf prototype (slope S = 1) at `ratio` times the cutoff.
// The high shelf is its mirror image, so its gain is the same function of 1 / ratio.
static float shelf_gain(float db, double ratio) {

	double A = pow(10.0, db / 40.0);
	double im = sqrt(2.0 * A) * ratio;
	double num = A - ratio * ratio;
	double den = 1.0 - A * ratio * ratio;

	return (float)(A * sqrt((num * num + im * im) / (den * den + im * im)));
}

// Runs an impulse through bq_process and evaluates the DFT of the output at one frequency.
// Clears the filter's state first, so one filter can be measured several times.
static float measure_gain(biquad* bq, float frequency, float* phase_deg) {

	double w = 2.0 * TEST_PI * frequency / SAMPLE_RATE;
	double re = 0.0, im = 0.0;

	bq->prev_input_1 = 0.0f;
	bq->prev_input_2 = 0.0f;
	bq->prev_output_1 = 0.0f;
	bq->prev_output_2 = 0.0f;

	for (int n = 0; n < IMPULSE_LEN; n++){

		double y = bq_process(bq, n == 0 ? 1.0f : 0.0f);
		re += y * cos(w * n);
		im -= y * sin(w * n);
	}

	if (phase_deg != NULL){
		*phase_deg = (float)(atan2(im, re) * 180.0 / TEST_PI);
	}
	return (float)sqrt(re * re + im * im);
}

// Builds a filter and checks its gain at one frequency
static void check_gain(int filter_type, float q, float dbGain, float frequency, float expected, const char* message) {

	biquad* bq = bq_new(filter_type, CUTOFF, q, dbGain, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");

	float gain = measure_gain(bq, frequency, NULL);
	bq_destroy(bq);

	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(GAIN_TOL, expected, gain, message);
}

// Checks the gain at DC, at the cutoff and at Nyquist
static void check_response(int filter_type, float q, float dbGain, float expected_dc, float expected_cutoff, float expected_nyquist) {

	check_gain(filter_type, q, dbGain, 0.0f, expected_dc, "gain at DC");
	check_gain(filter_type, q, dbGain, CUTOFF, expected_cutoff, "gain at cutoff");
	check_gain(filter_type, q, dbGain, NYQUIST, expected_nyquist, "gain at Nyquist");
}

// Checks the gain at both edges of the band set by Q
static void check_band_edges(int filter_type, float q, float dbGain, float expected) {

	check_gain(filter_type, q, dbGain, lower_edge(q), expected, "gain at lower band edge");
	check_gain(filter_type, q, dbGain, upper_edge(q), expected, "gain at upper band edge");
}

// Checks that a filter's output is the same as its input
static void check_passthrough(biquad* bq) {

	const float input[] = { 1.0f, -0.5f, 0.25f, 0.0f, 0.75f, -1.0f };

	for (size_t i = 0; i < sizeof(input) / sizeof(input[0]); i++){

		TEST_ASSERT_FLOAT_WITHIN_MESSAGE(SAMPLE_TOL, input[i], bq_process(bq, input[i]), "output differs from input");
	}
}

// ---------- creation ----------

void bq_test_new_clears_state(void) {

	biquad* bq = bq_new(LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, bq->prev_input_1, "prev_input_1 not cleared");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, bq->prev_input_2, "prev_input_2 not cleared");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, bq->prev_output_1, "prev_output_1 not cleared");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, bq->prev_output_2, "prev_output_2 not cleared");
	bq_destroy(bq);
}

// ---------- frequency response ----------

void bq_test_lowpass_response(void) {

	// The gain at the cutoff is Q itself, so Q = 0.7071 gives the usual -3 dB
	check_response(LOWPASS, (float)sqrt(0.5), 0.0f, 1.0f, (float)sqrt(0.5), 0.0f);
	check_response(LOWPASS, TEST_Q, 0.0f, 1.0f, TEST_Q, 0.0f);
}

void bq_test_highpass_response(void) {

	check_response(HIGHPASS, (float)sqrt(0.5), 0.0f, 0.0f, (float)sqrt(0.5), 1.0f);
	check_response(HIGHPASS, TEST_Q, 0.0f, 0.0f, TEST_Q, 1.0f);
}

void bq_test_bandpass_response(void) {

	check_response(BANDPASS, TEST_Q, 0.0f, 0.0f, 1.0f, 0.0f);
	check_band_edges(BANDPASS, TEST_Q, 0.0f, (float)sqrt(0.5));
}

void bq_test_notch_response(void) {

	check_response(NOTCH, TEST_Q, 0.0f, 1.0f, 0.0f, 1.0f);
	check_band_edges(NOTCH, TEST_Q, 0.0f, (float)sqrt(0.5));
}

void bq_test_peak_response(void) {

	// At the band edges a peak has half of its gain in dB
	check_response(PEAK, TEST_Q, TEST_DB, 1.0f, db_to_gain(TEST_DB), 1.0f);
	check_band_edges(PEAK, TEST_Q, TEST_DB, db_to_gain(TEST_DB / 2.0f));

	check_response(PEAK, TEST_Q, -TEST_DB, 1.0f, db_to_gain(-TEST_DB), 1.0f);
	check_band_edges(PEAK, TEST_Q, -TEST_DB, db_to_gain(-TEST_DB / 2.0f));
}

void bq_test_lowshelf_response(void) {

	const float gains[] = { TEST_DB, -TEST_DB };

	for (int i = 0; i < 2; i++){

		float db = gains[i];
		check_response(LOWSHELF, TEST_Q, db, db_to_gain(db), db_to_gain(db / 2.0f), 1.0f);

		// The gain at the cutoff doesn't depend on the slope, so check either side of it too
		check_gain(LOWSHELF, TEST_Q, db, warped_frequency(0.5), shelf_gain(db, 0.5), "slope below cutoff");
		check_gain(LOWSHELF, TEST_Q, db, warped_frequency(2.0), shelf_gain(db, 2.0), "slope above cutoff");
	}
}

void bq_test_highshelf_response(void) {

	const float gains[] = { TEST_DB, -TEST_DB };

	for (int i = 0; i < 2; i++){

		float db = gains[i];
		check_response(HIGHSHELF, TEST_Q, db, 1.0f, db_to_gain(db / 2.0f), db_to_gain(db));

		check_gain(HIGHSHELF, TEST_Q, db, warped_frequency(0.5), shelf_gain(db, 2.0), "slope below cutoff");
		check_gain(HIGHSHELF, TEST_Q, db, warped_frequency(2.0), shelf_gain(db, 0.5), "slope above cutoff");
	}
}

void bq_test_allpass_response(void) {

	float at_lower, at_cutoff, at_upper;

	check_response(ALLPASS, TEST_Q, 0.0f, 1.0f, 1.0f, 1.0f);
	check_band_edges(ALLPASS, TEST_Q, 0.0f, 1.0f);

	biquad* bq = bq_new(ALLPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");
	measure_gain(bq, lower_edge(TEST_Q), &at_lower);
	measure_gain(bq, CUTOFF, &at_cutoff);
	measure_gain(bq, upper_edge(TEST_Q), &at_upper);
	bq_destroy(bq);

	// The phase falls from 0 to -360 degrees. atan2 reports -270 as +90, and -180 with either sign.
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(PHASE_TOL_DEG, -90.0f, at_lower, "phase at lower band edge");
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(PHASE_TOL_DEG, 180.0f, fabsf(at_cutoff), "phase at cutoff");
	TEST_ASSERT_FLOAT_WITHIN_MESSAGE(PHASE_TOL_DEG, 90.0f, at_upper, "phase at upper band edge");
}

// ---------- special cases ----------

void bq_test_flat_at_zero_gain(void) {

	const int types[] = { PEAK, LOWSHELF, HIGHSHELF };

	for (int i = 0; i < 3; i++){

		biquad* bq = bq_new(types[i], CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
		TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");
		check_passthrough(bq);
		bq_destroy(bq);
	}
}

void bq_test_stable_across_settings(void) {

	const float cutoffs[] = { 20.0f, 1000.0f, 12000.0f, 0.49f * SAMPLE_RATE };
	const float qs[] = { 0.5f, 10.0f };
	const float gains[] = { -TEST_DB, TEST_DB };

	for (int type = LOWPASS; type <= ALLPASS; type++){
		for (int i = 0; i < 4; i++){
			for (int j = 0; j < 2; j++){
				for (int k = 0; k < 2; k++){

					biquad* bq = bq_new(type, cutoffs[i], qs[j], gains[k], SAMPLE_RATE);
					TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");

					// Both poles are inside the unit circle when |a2| < 1 and |a1| < 1 + a2
					double a1 = bq->a1, a2 = bq->a2;
					TEST_ASSERT_TRUE_MESSAGE(fabs(a2) < 1.0, bq->type);
					TEST_ASSERT_TRUE_MESSAGE(fabs(a1) < 1.0 + a2, bq->type);
					bq_destroy(bq);
				}
			}
		}
	}
}

// ---------- processing ----------

void bq_test_process_impulse(void) {

	biquad* bq = bq_new(LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");

	// Easy coefficients, so the expected output can be worked out by hand from
	// y[n] = b0*x[n] + b1*x[n-1] + b2*x[n-2] - a1*y[n-1] - a2*y[n-2]
	bq->b0 = 0.5f;
	bq->b1 = 0.25f;
	bq->b2 = 0.125f;
	bq->a1 = -0.5f;
	bq->a2 = 0.25f;

	const float input[] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	const float expected[] = { 0.5f, 0.5f, 0.25f, 0.0f, -0.0625f };

	for (int i = 0; i < 5; i++){

		float output = bq_process(bq, input[i]);
		TEST_ASSERT_FLOAT_WITHIN_MESSAGE(SAMPLE_TOL, expected[i], output, "impulse response");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(input[i], bq->prev_input_1, "prev_input_1 not stored");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(output, bq->prev_output_1, "prev_output_1 not stored");
	}
	bq_destroy(bq);
}

// ---------- updating ----------

void bq_test_update_matches_new(void) {

	for (int type = LOWPASS; type <= ALLPASS; type++){

		// Start from a different type, frequency, Q and gain, so every setting has to change
		int start_type = (type == LOWPASS) ? HIGHPASS : LOWPASS;
		biquad* updated = bq_new(start_type, 200.0f, 0.5f, 0.0f, SAMPLE_RATE);
		biquad* fresh = bq_new(type, 5000.0f, TEST_Q, 6.0f, SAMPLE_RATE);
		TEST_ASSERT_NOT_NULL_MESSAGE(updated, "bq_new failed");
		TEST_ASSERT_NOT_NULL_MESSAGE(fresh, "bq_new failed");

		bq_update(updated, type, 5000.0f, TEST_Q, 6.0f, SAMPLE_RATE);

		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->b0, updated->b0, "b0");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->b1, updated->b1, "b1");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->b2, updated->b2, "b2");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->a1, updated->a1, "a1");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(fresh->a2, updated->a2, "a2");
		TEST_ASSERT_EQUAL_STRING_MESSAGE(fresh->type, updated->type, "type");

		bq_destroy(updated);
		bq_destroy(fresh);
	}
}

void bq_test_update_preserves_state(void) {

	biquad* bq = bq_new(LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");

	float older_output = bq_process(bq, 1.0f);
	float newer_output = bq_process(bq, 0.5f);
	TEST_ASSERT_TRUE_MESSAGE(older_output != 0.0f && newer_output != 0.0f, "state should be non-zero before the update");

	bq_update(bq, HIGHPASS, 5000.0f, TEST_Q, 0.0f, SAMPLE_RATE);

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.5f, bq->prev_input_1, "prev_input_1 changed");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(1.0f, bq->prev_input_2, "prev_input_2 changed");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(newer_output, bq->prev_output_1, "prev_output_1 changed");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(older_output, bq->prev_output_2, "prev_output_2 changed");
	bq_destroy(bq);
}

void bq_test_update_null_is_safe(void) {

	bq_update(NULL, LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);	// passes if it doesn't crash
}

// ---------- invalid input ----------

void bq_test_process_null_returns_input(void) {

	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.5f, bq_process(NULL, 0.5f), "null filter should return its input");
	TEST_ASSERT_EQUAL_FLOAT_MESSAGE(-0.25f, bq_process(NULL, -0.25f), "null filter should return its input");
}

void bq_test_unknown_type_passthrough(void) {

	const int types[] = { -1, ALLPASS + 1 };

	for (int i = 0; i < 2; i++){

		biquad* created = bq_new(types[i], CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
		TEST_ASSERT_NOT_NULL_MESSAGE(created, "bq_new failed");
		check_passthrough(created);
		bq_destroy(created);

		biquad* updated = bq_new(LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
		TEST_ASSERT_NOT_NULL_MESSAGE(updated, "bq_new failed");
		bq_update(updated, types[i], CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
		check_passthrough(updated);
		bq_destroy(updated);
	}
}

void bq_test_new_rejects_invalid_settings(void) {

	for (size_t i = 0; i < NUM_INVALID; i++){

		biquad* bq = bq_new(LOWPASS, invalid_settings[i].frequency, invalid_settings[i].q, 0.0f, SAMPLE_RATE);
		TEST_ASSERT_NULL_MESSAGE(bq, "invalid frequency or Q accepted");
	}
}

void bq_test_update_rejects_invalid_settings(void) {

	biquad* bq = bq_new(LOWPASS, CUTOFF, TEST_Q, 0.0f, SAMPLE_RATE);
	TEST_ASSERT_NOT_NULL_MESSAGE(bq, "bq_new failed");
	biquad before = *bq;

	for (size_t i = 0; i < NUM_INVALID; i++){

		bq_update(bq, HIGHPASS, invalid_settings[i].frequency, invalid_settings[i].q, 0.0f, SAMPLE_RATE);

		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.b0, bq->b0, "b0 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.b1, bq->b1, "b1 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.b2, bq->b2, "b2 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.a1, bq->a1, "a1 changed");
		TEST_ASSERT_EQUAL_FLOAT_MESSAGE(before.a2, bq->a2, "a2 changed");
		TEST_ASSERT_EQUAL_STRING_MESSAGE(before.type, bq->type, "type changed");
	}
	bq_destroy(bq);
}

void bq_test_shelves_accept_any_q(void) {

	// The shelves don't use Q, so a Q of 0 shouldn't be rejected
	check_gain(LOWSHELF, 0.0f, TEST_DB, 0.0f, db_to_gain(TEST_DB), "low shelf with Q = 0");
	check_gain(HIGHSHELF, 0.0f, TEST_DB, NYQUIST, db_to_gain(TEST_DB), "high shelf with Q = 0");
}
