#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "effect_registry.h"
#include "fx_chain.h"
#include "control_def.h"


void fx_chain_init(fx_chain* chain) {

    chain->module_count = 0;
}

void fx_chain_free(fx_chain* chain) {

	effects_engine* engine;
    free_func freedom;
    int m_num = chain->module_count;

    for (int i = 0; i < m_num; i++) {

		engine = chain->slots[i].engine;
        freedom = chain->slots[i].engine->freedom;
        freedom(engine);
		free(engine);

		chain->slots[i].engine = NULL;
        chain->slots[i].process_func = NULL;
    }
	chain->module_count = 0;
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

int build_dflt_signal_config(fx_chain* chain, int sample_rate, int buffer_size) {

	int append_err = 0;
	const fx_reg* reg;

	for (int i = 0; i < dflt_num_effects; i++) {

		reg = fx_registry_find(dflt_signal_config[i]);
		if (reg != NULL) {

			effects_engine* engine = calloc(1, reg->size);
			if (engine == NULL) {
				
				fprintf(stderr, "Failed to allocate memory for engine: %s", dflt_signal_config[i]);
				fx_chain_free(chain);
				return 1;
			}

			reg->start_the_func(engine, sample_rate, buffer_size);
			append_err = fx_chain_append(chain, engine, engine->prcs);
			if (append_err != 0) {
				
				fprintf(stderr, "Failed to append engine: %s", dflt_signal_config[i]);
				engine->freedom(engine);
				free(engine);

				fx_chain_free(chain);
				return 1;
			}
		}
		else {
			fprintf(stderr, "Could not find effect: %s in the registry\n", dflt_signal_config[i]);
			fx_chain_free(chain);
			return 1;
		}
	}
	return 0;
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