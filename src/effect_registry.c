#include <string.h>
#include "effect_registry.h"
#include "gain_effects.h"

// Wrappers. Each effect's own initializer takes its own engine type (gain_engine*, amp_model*, ...),
// so it can't be stored in the table directly. A wrapper gives it the common init_func shape.
// The cast is safe because base is the first member of every engine struct.
static void init_gain(effects_engine* engine, int sample_rate, int buffer_size) {

	build_fav_distort_1((gain_engine*)engine, sample_rate, buffer_size);
}

// One entry per effect. To register another, write its wrapper above and add a line here
const fx_reg fx_registry[] = {
	{ .name = "distortion", .size = sizeof(gain_engine), .start_the_func = init_gain },
};

// Counted from the table, so it can never disagree with it
const int fx_registry_count = sizeof(fx_registry) / sizeof(fx_registry[0]);

const fx_reg* fx_registry_find(const char* name) {

	if (name == NULL) {
		return NULL;
	}

	for (int i = 0; i < fx_registry_count; i++) {
		
		if (strcmp(fx_registry[i].name, name) == 0) {
			
			return &fx_registry[i];
		}
	}
	return NULL;
}