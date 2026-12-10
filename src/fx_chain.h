#ifndef FX_CHAIN_H
#define FX_CHAIN_H

#include "effects_engine.h"

#define MAX_EFFECTS         	12                          // Chosen arbitrarily, will likely rise

static const char* const dflt_signal_config[] = {"compressor", "distortion", "tube_amp_head", "phaser", "freeverb_reverb", "tremolo", "amp_cab", "master"};
static const int dflt_num_effects = sizeof(dflt_signal_config) / sizeof(dflt_signal_config[0]);

typedef struct {

	effects_engine* engine;									// The effects object needed by the processing function
	prcs_function process_func;								// The processing function itself

} fx_module;

typedef struct fx_chain {

	fx_module slots[MAX_EFFECTS];
	int module_count;

} fx_chain;

void fx_chain_init(fx_chain* chain);
void fx_chain_free(fx_chain* chain);
int fx_chain_append(fx_chain* chain, effects_engine* engine, prcs_function process_func);
void process_fx_chain(fx_chain* chain, const float* in_buf, float* out_buf, int buffer_size);

fx_module* fx_chain_get_module(fx_chain* chain, int index);
int fx_chain_get_count(fx_chain* chain);
int build_dflt_signal_config(fx_chain* chain, int sample_rate, int buffer_size);

void mono_to_stereo(float* out_buffer, int mono_size);

#endif