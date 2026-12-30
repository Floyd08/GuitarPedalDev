#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "effect_registry.h"
#include "fx_chain.h"
#include "control_def.h"
#include "plat_alloc.h"

static bool enabled_effects[CHAIN_SLOTS] = {false};
static effects_engine* fx_pointers[CHAIN_SLOTS] = {NULL};

static effects_engine* create_fx_engine(const fx_reg* reg, int sample_rate, int buffer_size);
static void destroy_fx_engine(const fx_reg* reg, effects_engine* engine);
static void destroy_all_engines(void);
static int find_slot(const char* effect_name);


// set up or tear down the signal path

// initializes one of each effect named in ordered_effects[]
int fx_chain_init(fx_chain* chain, int sample_rate, int buffer_size) {

    fx_chain_clear(chain);
	destroy_all_engines();

	for (int i = 0; i < CHAIN_SLOTS; i++){

		const fx_reg* reg = fx_registry_find(ordered_effects[i]);
		if (reg == NULL) {

			fprintf(stderr, "Could not find effect: %s in the registry\n", ordered_effects[i]);
			destroy_all_engines();
			return 1;
		}

		fx_pointers[i] = create_fx_engine(reg, sample_rate, buffer_size);
		if (fx_pointers[i] == NULL) {

			fprintf(stderr, "Failed to create effects engine: %s\n", ordered_effects[i]);
			destroy_all_engines();
			return 1;
		}
		enabled_effects[i] = false;
	}

	return 0;
}

void fx_chain_clear(fx_chain* chain) {
	chain->module_count = 0;
}

void fx_chain_free(fx_chain* chain) {

	fx_chain_clear(chain);
	destroy_all_engines();
}

effects_engine* get_fx_pointer(int index) {
	return fx_pointers[index];
}


// process the fx chain
void process_fx_chain(fx_chain* chain, const float* in_buf, float* out_buf, int buffer_size) {

    int m_num = chain->module_count, i = 0;
   
    memcpy( out_buf, in_buf, buffer_size * sizeof(float) );
    while (i < m_num) {

        chain->slots[i].process_func(chain->slots[i].engine, out_buf, out_buf, buffer_size);
        i++;
    }
}

fx_module* fx_chain_get_module(fx_chain* chain, int index) {

	if (index < 0 || index >= chain->module_count) {
		fprintf(stderr, "get_module: index out of bounds\n");
		return NULL;
	}

	return &chain->slots[index];
}

int fx_chain_get_count(fx_chain* chain) {

	return chain->module_count;
}


// setting the signal path

int add_fx(const char* effect_name) {

	int slot = find_slot(effect_name);
	if (slot < 0) {

		fprintf(stderr, "Failed to add effects engine: %s\n", effect_name ? effect_name : "(null)");
		return 1;
	}
	enabled_effects[slot] = true;
	return 0;
}

int remove_fx(const char* effect_name) {

	int slot = find_slot(effect_name);
	if (slot < 0) {

		fprintf(stderr, "Failed to remove effects engine: %s\n", effect_name ? effect_name : "(null)");
		return 1;
	}
	enabled_effects[slot] = false;
	return 0;
}

int rebuild_fxchain(fx_chain* chain) {

	fx_chain_clear(chain);

	for (int i = 0; i < CHAIN_SLOTS; i++) {

		if (enabled_effects[i]) {

			if (fx_chain_append(chain, fx_pointers[i], fx_pointers[i]->prcs) != 0) {

				fprintf(stderr, "Failed to append effect: %s\n", ordered_effects[i]);
				return 1;
			}
		}
	}
	return 0;
}

int fx_chain_append(fx_chain* chain, effects_engine* engine, prcs_function process_func) {

    if(chain->module_count >= MAX_EFFECTS || engine == NULL || process_func == NULL) {
        return 1;
    }

    chain->slots[chain->module_count].engine = engine;
    chain->slots[chain->module_count].process_func = process_func;
    chain->module_count++;

    return 0;
}

int build_dflt_signal_config(fx_chain* chain) {

	for (int i = 0; i < dflt_num_effects; i++) {

		if (add_fx(dflt_signal_config[i]) != 0) {
			return 1;
		}
	}
	return rebuild_fxchain(chain);
}


// Helper functions
static effects_engine* create_fx_engine(const fx_reg* reg, int sample_rate, int buffer_size) {

	if (reg == NULL) {
		return NULL;
	}

	//effects_engine* engine = calloc(1, reg->size);
	effects_engine* engine = plat_alloc(PLAT_MEM_FAST, reg->size);
	if (engine == NULL) {

		fprintf(stderr, "Failed to allocate memory for engine: %s\n", reg->name);
		return NULL;
	}

	reg->start_the_func(engine, sample_rate, buffer_size);
	return engine;
}

static void destroy_fx_engine(const fx_reg* reg, effects_engine* engine) {

	if (engine == NULL || reg == NULL) {
		return;
	}

	if (engine->freedom != NULL) {

		engine->freedom(engine);
	}
	//free(engine);
	plat_free(engine, reg->size);

}

static int find_slot(const char* effect_name) {

	if (effect_name == NULL) {
		return -1;
	}
	for (int i = 0; i < CHAIN_SLOTS; i++) {

		if (strcmp(ordered_effects[i], effect_name) == 0) {
			return i;
		}
	}
	return -1;
}

static void destroy_all_engines(void) {

	for (int i = 0; i < CHAIN_SLOTS; i++) {

		const fx_reg* reg = fx_registry_find(ordered_effects[i]);
		destroy_fx_engine(reg, fx_pointers[i]);
		fx_pointers[i] = NULL;
		enabled_effects[i] = false;
	}
}

//takes the output buffer in a mono state. Works back through the array, duplicating the mono input
void mono_to_stereo(float* out_buffer, int mono_size) {

    int stereo_length = mono_size * 2;
    int i = mono_size - 1, j = stereo_length - 1;       //set i to the index of the last mono sample in the buffer, set j to the last index of the buffer

    while (i >= 0) {

        out_buffer[j] = out_buffer[i];
        j--;
        out_buffer[j] = out_buffer[i];
        j--;
        i--;
    }
}