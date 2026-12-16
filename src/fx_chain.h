#ifndef FX_CHAIN_H
#define FX_CHAIN_H

#include <stdbool.h>
#include "effects_engine.h"

#define MAX_EFFECTS		16                          										// Chosen arbitrarily, will likely rise
#define CHAIN_SLOTS 	( (int) (sizeof(ordered_effects) / sizeof(ordered_effects[0])) )

// maintains a list of ALL effects in the fixed order, and records if they are active
static const char* const ordered_effects[] = {
	"EQ", "compressor", "distortion", "bitcrusher", "tube_amp_head", "phaser", "chorus", "flanger",
	"delay", "freeverb_reverb", "harmonic_tremolo", "tremolo", "tube_amp_cab", "master_effects"
};

// used to set up the default signal chain
static const char* const dflt_signal_config[] = {"compressor", "distortion", "tube_amp_head", "phaser", "freeverb_reverb", "tremolo", "tube_amp_cab", "master_effects"};
static const int dflt_num_effects = sizeof(dflt_signal_config) / sizeof(dflt_signal_config[0]);

typedef struct {

	effects_engine* engine;									// The effects object needed by the processing function
	prcs_function process_func;								// The processing function itself

} fx_module;

typedef struct fx_chain {

	fx_module slots[MAX_EFFECTS];
	int module_count;

} fx_chain;

int fx_chain_init(fx_chain* chain, int sample_rate, int buffer_size);
void fx_chain_clear(fx_chain* chain);
void fx_chain_free(fx_chain* chain);

void process_fx_chain(fx_chain* chain, const float* in_buf, float* out_buf, int buffer_size);

fx_module* fx_chain_get_module(fx_chain* chain, int index);
effects_engine* get_fx_pointer(int index);
int fx_chain_get_count(fx_chain* chain);

int add_fx(const char* effect_name);
int remove_fx(const char* effect_name);
int rebuild_fxchain(fx_chain* chain);
int fx_chain_append(fx_chain* chain, effects_engine* engine, prcs_function process_func);
int build_dflt_signal_config(fx_chain* chain);

void mono_to_stereo(float* out_buffer, int mono_size);

#endif