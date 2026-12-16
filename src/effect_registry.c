#include <string.h>
#include "effect_registry.h"
#include "gain_effects.h"
#include "master_effects.h"
#include "gain_effects.h"
#include "EQ_effects.h"
#include "compressor_effects.h"
#include "amplitude_effects.h"
#include "delay_effects.h"
#include "modulation_effects.h"
#include "reverb_effects.h"
#include "bitcrush_effects.h"
#include "amp_model.h"

// Wrappers. Each effect's own initializer takes its own engine type (gain_engine*, amp_model*, ...),
// so it can't be stored in the table directly. A wrapper gives it the common init_func shape.
// The cast is safe because base is the first member of every engine struct.

static void init_compressor(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	compressor_init((compressor_engine*) engine, sample_rate);
}
static void init_EQ(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	EQ_init((EQ_engine*) engine, sample_rate);
}
static void init_gain(effects_engine* engine, int sample_rate, int buffer_size) {
	build_fav_distort_1((gain_engine*)engine, sample_rate, buffer_size);
}
static void init_bitcrush(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	bitcrush_init((bit_engine*) engine, sample_rate);
}
static void init_amp_head(effects_engine* engine, int sample_rate, int buffer_size) {
	amp_head_init((amp_head*) engine, sample_rate, buffer_size);
}
static void init_chorus(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	chorus_modulation_init((chorus_modulation_engine*) engine, sample_rate);
}
static void init_flanger(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	flanger_modulation_init((flanger_modulation_engine*) engine, sample_rate);
}
static void init_phaser(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	phaser_modulation_init((phaser_modulation_engine*) engine, sample_rate);
}
static void init_delay(effects_engine* engine, int sample_rate, int buffer_size) {
	delay_engine_init((delay_engine*) engine, sample_rate, buffer_size);
}
static void init_sap_reverb(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	series_ap_reverb_engine_init((series_ap_reverb_engine*) engine, sample_rate);
}
static void init_freeverb_reverb(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	freeverb_reverb_engine_init((freeverb_reverb_engine*) engine, sample_rate);
}
static void init_tremolo(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	tremolo_amplitude_init((tremolo_amplitude_engine*) engine, sample_rate);
}
static void init_harmonic_trem(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	harmonic_tremolo_amplitude_init((harmonic_trem_amplitude_engine*) engine, sample_rate);
}
static void init_amp_cab(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)buffer_size;
	amp_cab_init((amp_cab*) engine, sample_rate);
}
static void init_amp_model(effects_engine* engine, int sample_rate, int buffer_size) {
	amp_model_init((amp_model*) engine, sample_rate, buffer_size);
}
static void init_master(effects_engine* engine, int sample_rate, int buffer_size) {
	(void)sample_rate;
	master_effects_init((master_effects_engine*) engine, buffer_size);
}


// One entry per effect. To register another, write its wrapper above and add a line here
const fx_reg fx_registry[] = {
	{ .name = "compressor", .size = sizeof(compressor_engine), .start_the_func = init_compressor },
	{ .name = "EQ", .size = sizeof(EQ_engine), .start_the_func = init_EQ },
	{ .name = "distortion", .size = sizeof(gain_engine), .start_the_func = init_gain },
	{ .name = "bitcrusher", .size = sizeof(bit_engine), .start_the_func = init_bitcrush },
	{ .name = "tube_amp_head", .size = sizeof(amp_head), .start_the_func = init_amp_head },
	{ .name = "chorus", .size = sizeof(chorus_modulation_engine), .start_the_func = init_chorus },
	{ .name = "flanger", .size = sizeof(flanger_modulation_engine), .start_the_func = init_flanger },
	{ .name = "phaser", .size = sizeof(phaser_modulation_engine), .start_the_func = init_phaser },
	{ .name = "delay", .size = sizeof(delay_engine), .start_the_func = init_delay },
	{ .name = "series_ap_reverb", .size = sizeof(series_ap_reverb_engine), .start_the_func = init_sap_reverb },
	{ .name = "freeverb_reverb", .size = sizeof(freeverb_reverb_engine), .start_the_func = init_freeverb_reverb },
	{ .name = "tremolo", .size = sizeof(tremolo_amplitude_engine), .start_the_func = init_tremolo },
	{ .name = "harmonic_tremolo", .size = sizeof(harmonic_trem_amplitude_engine), .start_the_func = init_harmonic_trem},
	{ .name = "tube_amp_cab", .size = sizeof(amp_cab), .start_the_func = init_amp_cab },
	{ .name = "amp_model", .size = sizeof(amp_model), .start_the_func = init_amp_model },
	{ .name = "master_effects", .size = sizeof(master_effects_engine), .start_the_func = init_master }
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