#include <stdint.h>
#include "unity.h"
#include "metrics.h"

void setUp(void) {}
void tearDown(void) {}

void test_totals(void);
void test_flags(void);
void test_wrap(void);
void test_period_reset(void);

int main(void) {

	UNITY_BEGIN();

	RUN_TEST(test_totals);
	RUN_TEST(test_flags);
	RUN_TEST(test_wrap);
	RUN_TEST(test_period_reset);

	return UNITY_END();
}

void test_totals(void) {

	callback_metrics clbk_mtrcs;
	clbk_metrics_init(&clbk_mtrcs);
	callback_metrics_snapshot snap;

	int num_cycles = 3;
	for (int i = 0; i < num_cycles; i++){

		update_clbk_metrics(&clbk_mtrcs, 100 + 100 * i, 0, 0);
	}
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap);

	uint32_t expected_clbk_time = 600, expected_num_clbks = 3;

	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_clbk_time, snap.aggregate_clbk_time, "total callback time");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_num_clbks, snap.total_clbks, "number of callbacks processed");
}

void test_flags(void) {

	callback_metrics clbk_mtrcs;
	clbk_metrics_init(&clbk_mtrcs);
	callback_metrics_snapshot snap;

	update_clbk_metrics(&clbk_mtrcs, 0, 1, 0);
	update_clbk_metrics(&clbk_mtrcs, 0, 0, 1);
	update_clbk_metrics(&clbk_mtrcs, 0, 1, 0);
	update_clbk_metrics(&clbk_mtrcs, 0, 1, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap);

	uint32_t expected_underflows = 3, expected_overflows = 1;

	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_underflows, snap.underflows, "total underflows");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_overflows, snap.overflows, "total overflows");
}

void test_wrap(void) {

	callback_metrics clbk_mtrcs;
	clbk_metrics_init(&clbk_mtrcs);
	callback_metrics_snapshot snap1, snap2;

	update_clbk_metrics(&clbk_mtrcs, UINT32_MAX - 1, 0, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap1);
	update_clbk_metrics(&clbk_mtrcs, 100, 0, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap2);

	uint32_t expected_difference = 100;
	uint32_t actual_difference = snap2.aggregate_clbk_time - snap1.aggregate_clbk_time;

	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_difference, actual_difference, "wrap failed");
	TEST_ASSERT_TRUE_MESSAGE(snap2.aggregate_clbk_time < snap1.aggregate_clbk_time, "counter did not wrap");
}

void test_period_reset(void) {

	callback_metrics clbk_mtrcs;
	clbk_metrics_init(&clbk_mtrcs);
	callback_metrics_snapshot snap1, snap2, snap3;

	update_clbk_metrics(&clbk_mtrcs, 10034, 0, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap1);
	clbk_metrics_new_period(&clbk_mtrcs);

	update_clbk_metrics(&clbk_mtrcs, 41, 0, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap2);
	clbk_metrics_new_period(&clbk_mtrcs);

	update_clbk_metrics(&clbk_mtrcs, 7, 0, 0);
	get_clbk_metrics_snapshot(&clbk_mtrcs, &snap3);

	uint32_t expected_longest_clbk_snap1 = 0;
	uint32_t expected_longest_clbk_snap2 = 10034;
	uint32_t expected_longest_clbk_snap3 = 41;

	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_longest_clbk_snap1, snap1.longest_clbk, "Period reset: snap1 value unexpected");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_longest_clbk_snap2, snap2.longest_clbk, "Period reset: snap2 value unexpected");
	TEST_ASSERT_EQUAL_UINT32_MESSAGE(expected_longest_clbk_snap3, snap3.longest_clbk, "Period reset: snap3 value unexpected");
}