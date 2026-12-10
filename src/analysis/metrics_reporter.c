// Builds on Windows, macOS and Linux. Its socket, thread and sleeping come from platform.c,
// so this file is the same everywhere.

#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "metrics_reporter.h"
#include "platform.h"

static void metrics_reporter_thread(void* arg);
static int compare_clbk_metrics(callback_metrics_snapshot* prev_snap, callback_metrics_snapshot* current_snap, char* tele_string, uint32_t* worst);

static plat_socket g_metrics_sock = PLAT_BAD_SOCKET;
static plat_thread* g_metrics_thread = NULL;      // NULL while the reporter isn't running
static plat_addr g_metrics_addr;                  // where the telemetry goes (127.0.0.1, METRICS_PORT)
static _Atomic int g_metrics_reporting = 0;

// starts the telemetry thread
int start_metrics_reporter(callback_metrics* metrics) {

	if (g_metrics_thread != NULL) {               // checks if the thread is running
		return 0;
	}

	// A socket on this computer (127.0.0.1), on any free port. It only sends, so the port
	// it sends from doesn't matter
	g_metrics_sock = plat_udp_open(0);
	if (g_metrics_sock == PLAT_BAD_SOCKET) {
		return -1;
	}

	g_metrics_addr.ip = PLAT_LOOPBACK;
	g_metrics_addr.port = METRICS_PORT;

	// set the loop flag for the metrics reporter thread
	atomic_store_explicit(&g_metrics_reporting, 1, memory_order_relaxed);
	g_metrics_thread = plat_thread_start(metrics_reporter_thread, metrics);
	if (g_metrics_thread == NULL) {

		atomic_store_explicit(&g_metrics_reporting, 0, memory_order_relaxed);
		plat_udp_close(g_metrics_sock);
		g_metrics_sock = PLAT_BAD_SOCKET;
		fprintf(stderr, "metrics reporter: could not start its thread\n");
		return -1;
	}

	return 0;
}

void stop_metrics_reporter(void) {

	if (g_metrics_thread == NULL) {
    	
		return;
	}

	atomic_store_explicit(&g_metrics_reporting, 0, memory_order_relaxed);
	plat_thread_join(g_metrics_thread);                 // waits for the thread to finish (up to REPORTER_SLEEPINESS ms), and frees it
	g_metrics_thread = NULL;

	plat_udp_close(g_metrics_sock);
	g_metrics_sock = PLAT_BAD_SOCKET;
}

//  The sender thread
static void metrics_reporter_thread(void* arg) {

	callback_metrics* metrics = (callback_metrics*) arg;

	uint32_t worst_callback = 0;
	callback_metrics_snapshot prev_snap, current_snap;
	char telemetry_string[MAX_LEN_TELEMETRY];
	
	get_clbk_metrics_snapshot(metrics, &prev_snap);
	clbk_metrics_new_period(metrics);
	while(atomic_load_explicit(&g_metrics_reporting, memory_order_relaxed)) {

		plat_sleep_ms(REPORTER_SLEEPINESS);
		get_clbk_metrics_snapshot(metrics, &current_snap);
		clbk_metrics_new_period(metrics);

		// The packet's length, or -1 if it didn't fit in telemetry_string. Then the string holds only
		// part of a packet, so nothing is sent this time
		int pkt_len = compare_clbk_metrics(&prev_snap, &current_snap, telemetry_string, &worst_callback);
		if (pkt_len > 0) {
    		plat_udp_send(g_metrics_sock, telemetry_string, (size_t)pkt_len, &g_metrics_addr);
		}

		prev_snap = current_snap;
	}
}

// Works out what changed since the last snapshot, and builds the packet. Returns its length (see package_telemetry)
static int compare_clbk_metrics(callback_metrics_snapshot* prev_snap, callback_metrics_snapshot* current_snap, char* tele_string, uint32_t* worst) {

	uint32_t d_clbks, d_agg_time, longest_clbk, d_underflows, d_overflows;
	uint32_t d_buckets[NUM_CLBK_BUCKETS];
	double avg_ms;

	d_clbks = current_snap->total_clbks - prev_snap->total_clbks;
	d_agg_time = current_snap->aggregate_clbk_time - prev_snap->aggregate_clbk_time;
	longest_clbk = current_snap->longest_clbk;
	d_underflows = current_snap->underflows - prev_snap->underflows;
	d_overflows = current_snap->overflows - prev_snap->overflows;

	// each bucket is a running total too, so its delta works the same way, wrap included
	for (int i = 0; i < NUM_CLBK_BUCKETS; i++) {
		d_buckets[i] = current_snap->clbk_buckets[i] - prev_snap->clbk_buckets[i];
	}

	if (longest_clbk > *worst){
		*worst = longest_clbk;
	}

	if (d_clbks > 0) {
		avg_ms = (double)d_agg_time / d_clbks / 1000.0;
	}
	else {
		avg_ms = 0.0;
	}

	int pkt_len = package_telemetry(tele_string, d_clbks, d_agg_time, longest_clbk, d_underflows, d_overflows,  d_buckets);
	// fprintf(stderr, "delta num callbacks: %u, delta aggregate time: %u, longest this cycle: %u\n", d_clbks, d_agg_time, longest_clbk);
	// fprintf(stderr, "delta overflows: %u, delta underflows: %u\n", d_overflows, d_underflows);
	fprintf(stderr, "average callback time: %.3f ms (worst so far: %.3f ms, budget: %.3f ms)\n", avg_ms, *worst / 1000.0, BUDGET_MS);

	return pkt_len;
}


