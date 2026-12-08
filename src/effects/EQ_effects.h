#ifndef EQ_FX_H
#define EQ_FX_H

#include "Biquad.h"
#include "control_def.h"

#define		MIN_EQ_LS			60			//The minimum frequency of the bass sweep
#define		MAX_EQ_LS			400			//The maximum frequency of the bass sweep
#define		DFLT_EQ_LSCF		230			//The default cutoff frequency of the Low Shelf filter
#define		DFLT_EQ_LSCF_SET	0.5

#define		MIN_EQ_HS			1500		//The minimum frequency of the mid sweep
#define		MAX_EQ_HS			8000		//The maximum frequency of the mid sweep
#define		DFLT_EQ_HSCF		4750		//The default cutoff frequency of the high Shelf filter
#define		DFLT_EQ_HSCF_SET	0.5			

#define		MIN_EQ_MP			500			//The minimum frequency of the treble sweep
#define		MAX_EQ_MP			2500		//The maximum frequency of the treble sweep
#define		DFLT_EQ_MPCF		1500		//The default centre frequency of the mid peaking filter
#define		DFLT_EQ_MPCF_SET	0.5

#define		MID_Q				1			//Q set for the mid peaking filter

#define 	MIN_GAIN_EQ			-15			//Used in the input conversion
#define 	MAX_GAIN_EQ			+15
#define		DFLT_GAIN			UNITY_GAIN	// Unity gain
#define		DFLT_GAIN_SET		0.5	

enum {
	EQ_CTRL_B_GAIN,						// Bass gain control
	EQ_CTRL_M_GAIN,						// Mid gain control
	EQ_CTRL_T_GAIN,						// Treble gain control
	EQ_CTRL_B_FREQ,						// Bass freq sweep control
	EQ_CTRL_M_FREQ,						// Bass freq sweep control
	EQ_CTRL_T_FREQ,						// Bass freq sweep control
	EQ_BYPASS,
	EQ_NUM_CONTROLS
};
extern const ControlDef EQ_controls[EQ_NUM_CONTROLS];

typedef struct {

	effects_engine base;				//included to imitate a supertype
	biquad* lsf;						//Low shelf filter
	float lsf_gain;						//current gain value for LSF
	float lsf_centre;					//current setting of the bass sweep control
	biquad* hsf;						//High shelf filter
	float hsf_gain;						//current gain value for HSF
	float hsf_centre;					//current setting of the treble sweep control
	biquad* mpf;						//mid peaking filter
	float mpf_gain;						//current gain value for mpf
	float mpf_centre;					//current setting of the mid sweep control
	int sample_rate;					//sample rate of the callback function

} EQ_engine;

void EQ_init(EQ_engine* eq, int sample_rate);
void process_EQ(effects_engine* engine, float *in_buf, float *out_buf, int buffer_size);

// void EQ_update_filter_gain(EQ_engine* eq, float new_gain, FILTER_TYPES f_type);
// void EQ_update_filter_centre(EQ_engine* eq, float new_centre_freq, FILTER_TYPES f_type);

float EQ_update_lsf_gain(effects_engine* engine, float new_gain);
float EQ_update_hsf_gain(effects_engine* engine, float new_gain);
float EQ_update_mpf_gain(effects_engine* engine, float new_gain);

float EQ_update_lsf_centre(effects_engine* engine, float new_gain);
float EQ_update_mpf_centre(effects_engine* engine, float new_gain);
float EQ_update_hsf_centre(effects_engine* engine, float new_gain);

float EQ_set_bypass(effects_engine* engine, float bypass);

void EQ_free(effects_engine* engine);

#endif