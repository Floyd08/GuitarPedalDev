#define _USE_MATH_DEFINES
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "effects_engine.h"
#include "dsp_tools.h"
#include "EQ_effects.h"

const ControlDef EQ_controls[EQ_NUM_CONTROLS] = {
	[EQ_CTRL_B_GAIN] = { .name = "eq_b_gain", .label = "Bass", .type = CTRL_KNOB, .row = EQ_ROW_NUM1, .default_value = DFLT_GAIN_SET, .update_func = EQ_update_lsf_gain, .units = "dB" },					
	[EQ_CTRL_M_GAIN] = { .name = "eq_m_gain", .label = "Mid", .type = CTRL_KNOB, .row = EQ_ROW_NUM1, .default_value = DFLT_GAIN_SET, .update_func = EQ_update_mpf_gain, .units = "dB"  },					
	[EQ_CTRL_T_GAIN] = { .name = "eq_t_gain", .label = "Treble", .type = CTRL_KNOB, .row = EQ_ROW_NUM1, .default_value = DFLT_GAIN_SET, .update_func = EQ_update_hsf_gain, .units = "dB"  },					
	[EQ_CTRL_B_FREQ] = { .name = "eq_b_freq", .label = "Bass Sweep", .type = CTRL_KNOB, .row = EQ_ROW_NUM2, .default_value = DFLT_EQ_LSCF_SET, .update_func = EQ_update_lsf_centre, .units = "Hz" },						
	[EQ_CTRL_M_FREQ] = { .name = "eq_m_freq", .label = "Mid Sweep", .type = CTRL_KNOB, .row = EQ_ROW_NUM2, .default_value = DFLT_EQ_MPCF_SET, .update_func = EQ_update_mpf_centre, .units = "Hz" },						
	[EQ_CTRL_T_FREQ] = { .name = "eq_t_freq", .label = "Treble Sweep", .type = CTRL_KNOB, .row = EQ_ROW_NUM2, .default_value = DFLT_EQ_HSCF_SET, .update_func = EQ_update_hsf_centre, .units = "Hz" },
	[EQ_BYPASS] = { .name = "eq_bypass", .label = "Bypass", .type = CTRL_KNOB, .row = EQ_ROW_NUM2, .default_value = OFF, .update_func = EQ_set_bypass, .units = "" }					
};

void EQ_init(EQ_engine* eq, int sample_rate) {

	effects_engine base;
	effects_engine_init(&base, "EQ");
	base.controls = EQ_controls;
	base.num_controls = EQ_NUM_CONTROLS;
	base.colour = "#DAA520";
	base.prcs = process_EQ;
	base.freedom = EQ_free;

	eq->base = base;
	eq->sample_rate = sample_rate;

	eq->lsf = bq_new(LOWSHELF, DFLT_EQ_LSCF, BUTTERWORTH_Q, DFLT_GAIN, sample_rate);
	eq->lsf_gain = DFLT_GAIN;
	EQ_update_lsf_gain(&eq->base, DFLT_GAIN_SET);
	eq->lsf_centre = DFLT_EQ_LSCF;
	EQ_update_lsf_centre(&eq->base, DFLT_EQ_LSCF_SET);

	eq->hsf = bq_new(HIGHSHELF, DFLT_EQ_HSCF, BUTTERWORTH_Q, DFLT_GAIN, sample_rate);
	eq->hsf_gain = DFLT_GAIN;
	EQ_update_hsf_gain(&eq->base, DFLT_GAIN_SET);
	eq->hsf_centre = DFLT_EQ_HSCF;
	EQ_update_hsf_centre(&eq->base, DFLT_EQ_HSCF_SET);

	eq->mpf = bq_new(PEAK, DFLT_EQ_MPCF, MID_Q, DFLT_GAIN, sample_rate);
	eq->mpf_gain = DFLT_GAIN;
	EQ_update_mpf_gain(&eq->base, DFLT_GAIN_SET);
	eq->mpf_centre = DFLT_EQ_MPCF;
	EQ_update_mpf_centre(&eq->base, DFLT_EQ_MPCF_SET);

	eq->base.bypass = OFF;
}

void process_EQ(effects_engine* engine, float *in_buf, float *out_buf, int buffer_size) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	if (eq->base.bypass == 0) {
		return;
	}

	float sample;
	//float max_abs_val = 0, abs_sample;
	for (int i = 0; i < buffer_size; i++) {
		
		sample = in_buf[i];
		sample = bq_process(eq->lsf, sample);
		sample = bq_process(eq->hsf, sample);
		sample = bq_process(eq->mpf, sample);
		out_buf[i] = sample;				
		// abs_sample = fabsf(sample);
		// max_abs_val = fmaxf(max_abs_val, abs_sample);
	}
	// printf("max absolute value of this block: %f\n", max_abs_val);
	//printf("EQ processed\n");
}


// These Update functions expect a linear range, between 0 - 1, coming in from the UI
float EQ_update_lsf_gain(effects_engine* engine, float bass) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	float new_gain = convert_to_range(bass, MIN_GAIN_EQ, MAX_GAIN_EQ);
	
	bq_update(eq->lsf, LOWSHELF, eq->lsf_centre, BUTTERWORTH_Q, new_gain, eq->sample_rate);
	eq->lsf_gain = new_gain;

	return new_gain;
}

float EQ_update_hsf_gain(effects_engine* engine, float treble) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	float new_gain = convert_to_range(treble, MIN_GAIN_EQ, MAX_GAIN_EQ);

	bq_update(eq->hsf, HIGHSHELF, eq->hsf_centre, BUTTERWORTH_Q, new_gain, eq->sample_rate);
	eq->hsf_gain = new_gain;

	return new_gain;
}

float EQ_update_mpf_gain(effects_engine* engine, float mid) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	float new_gain = convert_to_range(mid, MIN_GAIN_EQ, MAX_GAIN_EQ);
	
	bq_update(eq->mpf, PEAK, eq->mpf_centre, MID_Q, new_gain, eq->sample_rate);
	eq->mpf_gain = new_gain;

	return new_gain;
}

// These Update functions expect a linear range, between 0 - 1, coming in from the UI
float EQ_update_lsf_centre(effects_engine* engine, float bass_centre) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	float new_centre_freq = convert_to_range_exp(bass_centre, MIN_EQ_LS, MAX_EQ_LS);
	
	bq_update(eq->lsf, LOWSHELF, new_centre_freq, BUTTERWORTH_Q, eq->lsf_gain, eq->sample_rate);
	eq->lsf_centre = new_centre_freq;

	return new_centre_freq;
}

float EQ_update_mpf_centre(effects_engine* engine, float mid_centre) {
	
	EQ_engine* eq = (EQ_engine*)engine;

	float new_centre_freq = convert_to_range_exp(mid_centre, MIN_EQ_MP, MAX_EQ_MP);
	
	bq_update(eq->mpf, PEAK, new_centre_freq, MID_Q, eq->mpf_gain, eq->sample_rate);
	eq->mpf_centre = new_centre_freq;

	return new_centre_freq;
}

float EQ_update_hsf_centre(effects_engine* engine, float treble_centre) {
	
	EQ_engine* eq = (EQ_engine*)engine;
	
	float new_centre_freq = convert_to_range_exp(treble_centre, MIN_EQ_HS, MAX_EQ_HS);
	
	bq_update(eq->hsf, HIGHSHELF, new_centre_freq, BUTTERWORTH_Q, eq->hsf_gain, eq->sample_rate);
	eq->hsf_centre = new_centre_freq;

	return new_centre_freq;
}

float EQ_set_bypass(effects_engine* engine, float bypass) {

	EQ_engine* eq = (EQ_engine*)engine;

	int new_bypass = (int)bypass;
	eq->base.bypass = new_bypass;

	return new_bypass;
}


void EQ_free(effects_engine* engine) {

	EQ_engine* eq = (EQ_engine*)engine;

	bq_destroy(eq->lsf);
	bq_destroy(eq->hsf);
	bq_destroy(eq->mpf);
}