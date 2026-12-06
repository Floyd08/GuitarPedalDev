#ifndef METRICS_H
#define METRICS_H

#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>

#define BUDGET_US				2667
#define BUDGET_MS				2.667
#define MAX_LEN_TELEMETRY		1024			// 5 summary lines + 12 bucket lines: about 710 bytes worst case, under UDP's ~1400-byte safe size

// Callback-time histogram. Each bound is the upper edge of a bucket, in microseconds: a callback goes
// into the first bucket whose bound it doesn't exceed. The last bucket has no bound: it catches
// everything slower than the last one (Prometheus calls it le="+Inf").
#define NUM_CLBK_BOUNDS			11
#define NUM_CLBK_BUCKETS		(NUM_CLBK_BOUNDS + 1)
extern const uint32_t clbk_bucket_bounds_us[NUM_CLBK_BOUNDS];

// Atomic struct, the target for the Audio streams reporting
typedef struct {

	_Atomic uint32_t total_clbks;
	_Atomic uint32_t aggregate_clbk_time;
	_Atomic uint32_t	longest_clbk;				// longest callback so far in the current period. Written only by the callback
	_Atomic uint32_t longest_last_period;			// longest callback of the last completed period: what snapshots report
	_Atomic uint32_t underflows;
	_Atomic uint32_t overflows;

	// Histogram: how many callbacks have landed in each bucket, as running totals like the counters above.
	// Not cumulative here: bucket i counts only callbacks between bound i-1 and bound i.
	_Atomic uint32_t clbk_buckets[NUM_CLBK_BUCKETS];

	// Sequence counter for consistent snapshots: odd while update_clbk_metrics is writing, even otherwise. (not unlike a semaphor)
	_Atomic unsigned int seq;

	// Period handshake for longest_clbk. The reader increments period after each snapshot, the callback notices the change, publishes the finished period's longest into
	// longest_last_period, and starts a fresh maximum. The callback stays the only writer of every metric, so the seqlock still holds.
	_Atomic uint32_t period;						// written only by the reader, through clbk_metrics_new_period
	uint32_t last_period;							// the callback's own copy of period. Only the callback touches it

} callback_metrics;

// Plain copy of all metrics, taken from a single callback cycle.
typedef struct {

	uint32_t total_clbks;
	uint32_t aggregate_clbk_time;
	uint32_t longest_clbk;
	uint32_t underflows;
	uint32_t overflows;
	uint32_t clbk_buckets[NUM_CLBK_BUCKETS];

} callback_metrics_snapshot;

void clbk_metrics_init(callback_metrics* metrics);

void update_clbk_metrics(callback_metrics* metrics, uint32_t clbk_time, uint32_t underflows, uint32_t overflows);
void get_clbk_metrics_snapshot(const callback_metrics* metrics, callback_metrics_snapshot* out);
void clbk_metrics_new_period(callback_metrics* metrics);	// reader only: call once after each snapshot

// Builds a StatsD packet into tele_string (buf_size bytes). d_buckets holds each bucket's delta since the last packet.
// Returns the packet's length, or -1 if it didn't fit (the caller should skip that send).
int package_telemetry(char* tele_string, uint32_t d_clbks, uint32_t d_agg_time, uint32_t longest_clbk, uint32_t d_underflows, uint32_t d_overflows, const uint32_t d_buckets[NUM_CLBK_BUCKETS]);

#endif

