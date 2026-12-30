#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "platform.h"
#include "plat_alloc.h"
#include "effect_registry.h"

#ifndef NUM_BUFFERS
#define NUM_BUFFERS			1000			// per timed batch; the Seed's Makefile sets fewer, to fit in fast RAM
#endif

#define	SAMPLE_RATE			48000
#define BUFFER_SIZE			128
#define NUM_TEST_RUNS		51
#define MEDIAN_INDEX		(NUM_TEST_RUNS / 2)
#define BUDGET_US			2667

#define FREQ				647.0			// Hz: the same tone as the measurement test signals
#define AMPLITUDE			0.4f			// about -8 dBFS, like the test signals
#define TWO_PI				6.283185307179586

// A sine generator that carries on where the last buffer stopped, so buffers join without a click
typedef struct {
	double phase;						// where in the cycle we are, 0 to 2 pi
	double step;						// how far the phase moves per sample
} sine_gen;

static effects_engine* create_engine(const fx_reg* entry);
static void destroy_engine(effects_engine* engine, const fx_reg* entry);

static void sine_init(sine_gen* gen, double freq, int sample_rate);
static void sine_fill(sine_gen* gen, float* buf, int count);
static int compare_floats(const void* a, const void* b);

int profile_effect(const char* module_name);


#ifdef EXTERNAL_TEST_MAIN
int effect_profiler_main(void)      // on the Seed3: called by main in the test harness
{
	int failures = 0;
	for (int i = 0; i < fx_registry_count; i++) {
		failures += (profile_effect(fx_registry[i].name) != 0);
	}
	printf("PROFILE DONE %d\n", failures);
	return failures;
}
#else
int main(int argc, char *argv[])                      // on desktop: we run the good old main
{

	int process_err;

	if (argc == 2 && strcmp(argv[1], "--list") == 0) {
		
		for (int i = 0; i < fx_registry_count; i++) {
        	
			printf("%s\n", fx_registry[i].name);
    	}
		return 0;
	}
	else if (argc != 2) {

		fprintf(stderr, "usage: profile_effect <effect> | profile_effect --list\n");
		return 2;
	}

	const char* effect_name = argv[1];

	process_err = profile_effect(effect_name);
	if (process_err == 2) {
		return 2;			// effect not found
	}
	if (process_err != 0) {
		fprintf(stderr, "error: effect profiling failed\n");
		return 1;
	}

	return 0;
}
#endif

int profile_effect(const char* effect_name) {

	float median_run_us, worst_run_us = 0;
	static float runs[NUM_TEST_RUNS];

	// find the effect before doing any work, so a typo fails fast
	const fx_reg* entry = fx_registry_find(effect_name);
	if (entry == NULL) {

		fprintf(stderr, "error: unknown effect '%s'. Available effects:\n", effect_name);
		for (int i = 0; i < fx_registry_count; i++) {
			fprintf(stderr, "  %s\n", fx_registry[i].name);
		}
		return 2;
	}

	sine_gen gen;
	sine_init(&gen, FREQ, SAMPLE_RATE);
	effects_engine* engine = create_engine(entry);
	if (engine == NULL) {
		fprintf(stderr, "error: could not create effect '%s'\n", effect_name);
		return 1;
	}

	float sink = 0;
	static float batch[NUM_BUFFERS][BUFFER_SIZE];
	uint64_t start;

	for (int i = 0; i < NUM_TEST_RUNS; i++) {

		for (int j = 0; j < NUM_BUFFERS; j++) {

			sine_fill(&gen, batch[j], BUFFER_SIZE);
		}

		start = plat_now_us();
		for (int j = 0; j < NUM_BUFFERS; j++) {

			engine->prcs(engine, batch[j], batch[j], BUFFER_SIZE);
			sink += batch[j][0];									// use the output, so it can't be optimised away
		}

		runs[i] = (float)(plat_now_us() - start) /NUM_BUFFERS;
		if (runs[i] > worst_run_us) {
			worst_run_us = runs[i];
		}
	}

	qsort(runs, NUM_TEST_RUNS, sizeof(float), compare_floats);
	median_run_us = runs[MEDIAN_INDEX];

	printf("effect: %-17s --- median: %-12.3fus --- worst: %-12.3fus --- %-6.3f%% of budget\n", effect_name, median_run_us, worst_run_us, (median_run_us / BUDGET_US) * 100 );

	destroy_engine(engine, entry);
	return 0;
}

// Allocates and builds an engine from its registry entry. Returns NULL on failure
static effects_engine* create_engine(const fx_reg* entry) {

	effects_engine* engine = plat_alloc(PLAT_MEM_FAST, entry->size);
	if (engine == NULL) {
		return NULL;
	}

	entry->start_the_func(engine, SAMPLE_RATE, BUFFER_SIZE);
	engine->bypass = ON;												// engines start switched off

	return engine;
}

// Frees what the engine owns, then the engine itself.
static void destroy_engine(effects_engine* engine, const fx_reg* entry) {

	if (engine == NULL) {
		return;
	}
	
	if (engine->freedom != NULL) {							// NULL if init failed partway
		engine->freedom(engine);
	}
	
	plat_free(engine, entry->size);
}

static void sine_init(sine_gen* gen, double freq, int sample_rate) {

	gen->phase = 0.0;
	gen->step = TWO_PI * freq / sample_rate;
}

// Fills buf with the next count samples of the sine
static void sine_fill(sine_gen* gen, float* buf, int count) {

	for (int n = 0; n < count; n++) {

		buf[n] = AMPLITUDE * (float)sin(gen->phase);
		gen->phase += gen->step;
		if (gen->phase >= TWO_PI) {
			gen->phase -= TWO_PI;		// keep it small, so it never loses precision over a long run
		}
	}
}

static int compare_floats(const void* a, const void* b) {
	float x = *(const float*)a, y = *(const float*)b;
	return (x > y) - (x < y);			// -1, 0 or 1, without the overflow risk of subtracting
}