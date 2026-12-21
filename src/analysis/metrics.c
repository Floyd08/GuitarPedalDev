#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include <stdatomic.h>
#include "metrics.h"

static void increment_total_clbks(callback_metrics* metrics);
static void update_aggregate_clbk_time(callback_metrics* metrics, uint32_t clbk_time);
static void update_longest_clbk_time(callback_metrics* metrics, uint32_t clbk_time);
static void update_underflows(callback_metrics* metrics, uint32_t underflows);
static void update_overflows(callback_metrics* metrics, uint32_t overflows);
static void update_clbk_buckets(callback_metrics* metrics, uint32_t clbk_time);

// Dense from 100 to 500 us, where callbacks usually are now; then 70% of the budget (1867),
// the whole budget (2667), and one bound past it, to tell "just over" from "far over".
const uint32_t clbk_bucket_bounds_us[NUM_CLBK_BOUNDS] = { 100, 200, 300, 400, 500, 750, 1000, 1500, 1867, 2667, 4000 };

void clbk_metrics_init(callback_metrics* metrics) {

	atomic_store_explicit(&metrics->total_clbks, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->aggregate_clbk_time, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->longest_clbk, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->longest_last_period, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->overflows, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->underflows, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->seq, 0, memory_order_relaxed);
	atomic_store_explicit(&metrics->period, 0, memory_order_relaxed);
	metrics->last_period = 0;

	for (int i = 0; i < NUM_CLBK_BUCKETS; i++) {
		atomic_store_explicit(&metrics->clbk_buckets[i], 0, memory_order_relaxed);
	}
}


// write functions for the atomic struct
void update_clbk_metrics(callback_metrics* metrics, uint32_t clbk_time, uint32_t underflows, uint32_t overflows) {

	uint32_t seq = atomic_load_explicit(&metrics->seq, memory_order_relaxed);

	// Mark the update as in progress (odd). The release fence keeps the metric writes below from becoming visible before this mark.
	atomic_store_explicit(&metrics->seq, seq + 1, memory_order_relaxed);
	atomic_thread_fence(memory_order_release);

	increment_total_clbks(metrics);
	update_aggregate_clbk_time(metrics, clbk_time);
	update_longest_clbk_time(metrics, clbk_time);
	update_underflows(metrics, underflows);
	update_overflows(metrics, overflows);
	update_clbk_buckets(metrics, clbk_time);

	// Mark the update as finished (even). Release publishes the writes above.
	atomic_store_explicit(&metrics->seq, seq + 2, memory_order_release);
}

static void increment_total_clbks(callback_metrics* metrics) {

	uint32_t clbks = atomic_load_explicit(&metrics->total_clbks, memory_order_relaxed);
	atomic_store_explicit(&metrics->total_clbks, clbks + 1, memory_order_relaxed);
}

static void update_aggregate_clbk_time(callback_metrics* metrics, uint32_t clbk_time) {

	uint32_t total = atomic_load_explicit(&metrics->aggregate_clbk_time, memory_order_relaxed);
	atomic_store_explicit(&metrics->aggregate_clbk_time, total + clbk_time, memory_order_relaxed);
}

static void update_longest_clbk_time(callback_metrics* metrics, uint32_t clbk_time) {

	uint32_t longest = atomic_load_explicit(&metrics->longest_clbk, memory_order_relaxed);
	uint32_t period = atomic_load_explicit(&metrics->period, memory_order_relaxed);

	if (period != metrics->last_period) {
		// The reader has started a new period. Publish the finished period's longest,
		// then start the new period's maximum with this callback.
		metrics->last_period = period;
		atomic_store_explicit(&metrics->longest_last_period, longest, memory_order_relaxed);
		atomic_store_explicit(&metrics->longest_clbk, clbk_time, memory_order_relaxed);
	}
	else if (clbk_time > longest) {
		atomic_store_explicit(&metrics->longest_clbk, clbk_time, memory_order_relaxed);
	}
}

static void update_underflows(callback_metrics* metrics, uint32_t underflows) {

	uint32_t count = atomic_load_explicit(&metrics->underflows, memory_order_relaxed);
	atomic_store_explicit(&metrics->underflows, count + underflows, memory_order_relaxed);
}

static void update_overflows(callback_metrics* metrics, uint32_t overflows) {

	uint32_t count = atomic_load_explicit(&metrics->overflows, memory_order_relaxed);
	atomic_store_explicit(&metrics->overflows, count + overflows, memory_order_relaxed);
}

// Adds this callback to its bucket: the first one whose bound it doesn't exceed, or the last bucket if it exceeds them all.
// At most 11 comparisons, so it's cheap enough for the callback. Single writer, so load + store, like the other counters.
static void update_clbk_buckets(callback_metrics* metrics, uint32_t clbk_time) {

	int bucket = NUM_CLBK_BOUNDS;					// the last bucket: slower than every bound
	for (int i = 0; i < NUM_CLBK_BOUNDS; i++) {
		if (clbk_time <= clbk_bucket_bounds_us[i]) {
			bucket = i;
			break;
		}
	}

	uint32_t count = atomic_load_explicit(&metrics->clbk_buckets[bucket], memory_order_relaxed);
	atomic_store_explicit(&metrics->clbk_buckets[bucket], count + 1, memory_order_relaxed);
}

/* Copies all metrics from a single callback cycle. Never blocks the callback:
   if an update lands mid-copy, the reader just copies again. */
void get_clbk_metrics_snapshot(const callback_metrics* metrics, callback_metrics_snapshot* out) {

	uint32_t before, after;

	do {
		before = atomic_load_explicit(&metrics->seq, memory_order_acquire);

		out->total_clbks = atomic_load_explicit(&metrics->total_clbks, memory_order_relaxed);
		out->aggregate_clbk_time = atomic_load_explicit(&metrics->aggregate_clbk_time, memory_order_relaxed);
		out->longest_clbk = atomic_load_explicit(&metrics->longest_last_period, memory_order_relaxed);
		out->underflows = atomic_load_explicit(&metrics->underflows, memory_order_relaxed);
		out->overflows = atomic_load_explicit(&metrics->overflows, memory_order_relaxed);

		for (int i = 0; i < NUM_CLBK_BUCKETS; i++) {
			out->clbk_buckets[i] = atomic_load_explicit(&metrics->clbk_buckets[i], memory_order_relaxed);
		}

		/* Keeps the reads above from moving past the second counter read. */
		atomic_thread_fence(memory_order_acquire);
		after = atomic_load_explicit(&metrics->seq, memory_order_relaxed);

		/* Retry if an update was in progress at the start (odd) or
		   started or finished during the copy (counter changed). */
	} while ((before & 1u) || before != after);
}

/* Reader only: starts a new period for longest_clbk. Call it once, right after each snapshot.
   The callback picks up the change on its next run, so every callback lands in exactly one period,
   and each period's longest is reported once, by the snapshot after it ends. */
void clbk_metrics_new_period(callback_metrics* metrics) {

	atomic_fetch_add_explicit(&metrics->period, 1, memory_order_relaxed);
}

// helper functions

// builds a StatsD formatted packet to send over UDP
int package_telemetry(char* tele_string, uint32_t d_clbks, uint32_t d_agg_time, uint32_t longest_clbk, uint32_t d_underflows, uint32_t d_overflows, const uint32_t d_buckets[NUM_CLBK_BUCKETS]) {

	uint32_t avg_us;
	size_t buf_size = MAX_LEN_TELEMETRY * sizeof(char);

	if (d_clbks > 0) {
		avg_us = d_agg_time / d_clbks;
	}
	else {
		avg_us = 0;
	}

	int len = snprintf(tele_string, buf_size, 
		"pedal.callbacks:%" PRIu32 "|c\n"
		"pedal.callback.avg_us:%" PRIu32 "|g\n"
		"pedal.callback.longest_clbk:%" PRIu32 "|g\n"
		"pedal.underflows:%" PRIu32 "|c\n"
		"pedal.overflows:%" PRIu32 "|c\n", 
		d_clbks, avg_us, longest_clbk, d_underflows, d_overflows);
	if (len < 0 || (size_t)len >= buf_size) {
		return -1;
	}

	uint32_t cumulative = 0;
	for (int i = 0; i < NUM_CLBK_BUCKETS; i++) {

		cumulative += d_buckets[i];
		int n;
		if (i < NUM_CLBK_BOUNDS) {
			n = snprintf(tele_string + len, buf_size - (size_t)len, "pedal_callback_us_bucket:%" PRIu32 "|c|#le:%" PRIu32 "\n",
						cumulative, clbk_bucket_bounds_us[i]);
		}
		else {
			n = snprintf(tele_string + len, buf_size - (size_t)len, "pedal_callback_us_bucket:%" PRIu32 "|c|#le:+Inf\n", cumulative);
		}
		if (n < 0 || (size_t)n >= buf_size - (size_t)len) {
			return -1;
		}
		len += n;
	}

	return len;
}