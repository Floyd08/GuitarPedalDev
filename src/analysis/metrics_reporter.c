#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <windows.h>
#include "metrics_reporter.h"

static DWORD WINAPI metrics_reporter_thread(LPVOID arg);
static void compare_clbk_metrics(callback_metrics_snapshot* prev_snap, callback_metrics_snapshot* current_snap, char* tele_string, uint32_t* worst);
static void metrics_setup_failure(void);

static SOCKET g_metrics_sock = INVALID_SOCKET;
static HANDLE g_metrics_thread = NULL;
static struct sockaddr_in g_metrics_addr;
static _Atomic int g_metrics_reporting = 0;

// starts the telemetry thread
int start_metrics_reporter(callback_metrics* metrics) {

	if (g_metrics_thread != NULL) {               // checks if the thread is running
		return 0;
	}

	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
		return -1;
	}
	g_metrics_sock = socket(AF_INET, SOCK_DGRAM, 0);
	if (g_metrics_sock == INVALID_SOCKET) {
		metrics_setup_failure();
		return -1;
	}

	memset(&g_metrics_addr, 0, sizeof g_metrics_addr);
	g_metrics_addr.sin_family = AF_INET;
	g_metrics_addr.sin_port = htons(METRICS_PORT);
	g_metrics_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	// set the loop flag for the metrics reporter thread
	atomic_store_explicit(&g_metrics_reporting, 1, memory_order_relaxed);
	g_metrics_thread = CreateThread(NULL, 0, metrics_reporter_thread, metrics, 0, NULL);
	if (g_metrics_thread == NULL) {

		atomic_store_explicit(&g_metrics_reporting, 0, memory_order_relaxed);
		metrics_setup_failure(); 
		fprintf(stderr, "metrics reporter: CreateThread failed (%lu)\n", GetLastError());
		return -1;
	}

	return 0;
}

void stop_metrics_reporter(void) {

	if (g_metrics_thread == NULL) {
    	
		return;
	}

	atomic_store_explicit(&g_metrics_reporting, 0, memory_order_relaxed);
	WaitForSingleObject(g_metrics_thread, INFINITE);
	CloseHandle(g_metrics_thread);
	g_metrics_thread = NULL;

	closesocket(g_metrics_sock);
	g_metrics_sock = INVALID_SOCKET;
	WSACleanup();
}

static void metrics_setup_failure(void) {

	if (g_metrics_sock != INVALID_SOCKET) {
		closesocket(g_metrics_sock);
		g_metrics_sock = INVALID_SOCKET;
	}
	WSACleanup();
}

//  The sender thread
static DWORD WINAPI metrics_reporter_thread(LPVOID arg) {

	callback_metrics* metrics = (callback_metrics*) arg;

	uint32_t worst_callback = 0;
	callback_metrics_snapshot prev_snap, current_snap;
	char telemetry_string[MAX_LEN_TELEMETRY];
	
	get_clbk_metrics_snapshot(metrics, &prev_snap);
	clbk_metrics_new_period(metrics);
	while(atomic_load_explicit(&g_metrics_reporting, memory_order_relaxed)) {

		Sleep(REPORTER_SLEEPINESS);
		get_clbk_metrics_snapshot(metrics, &current_snap);
		clbk_metrics_new_period(metrics);

		compare_clbk_metrics(&prev_snap, &current_snap, telemetry_string, &worst_callback);
		size_t pkt_len = strlen(telemetry_string);
		if (pkt_len > 0) {
    		sendto(g_metrics_sock, telemetry_string, (int)pkt_len, 0, (const struct sockaddr *)&g_metrics_addr, sizeof g_metrics_addr);
		}

		prev_snap = current_snap;
	}

	return 0;
}

static void compare_clbk_metrics(callback_metrics_snapshot* prev_snap, callback_metrics_snapshot* current_snap, char* tele_string, uint32_t* worst) {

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

	package_telemetry(tele_string, d_clbks, d_agg_time, longest_clbk, d_underflows, d_overflows,  d_buckets);
	// fprintf(stderr, "delta num callbacks: %u, delta aggregate time: %u, longest this cycle: %u\n", d_clbks, d_agg_time, longest_clbk);
	// fprintf(stderr, "delta overflows: %u, delta underflows: %u\n", d_overflows, d_underflows);
	fprintf(stderr, "average callback time: %.3f ms (worst so far: %.3f ms, budget: %.3f ms)\n", avg_ms, *worst / 1000.0, BUDGET_MS);

	
}


