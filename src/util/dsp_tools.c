#define _USE_MATH_DEFINES
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "dsp_tools.h"

// Envelope Follower
void envelope_follower_init(envelope_follower* e_fol, float attack_t, float release_t, int sample_rate) {

	e_fol->state = 0;
	e_fol->attack_time_ms = attack_t;
	e_fol->attack_alpha = expf( -1.0f / (sample_rate * 0.001f * attack_t) );
	e_fol->release_time_ms = release_t;
	e_fol->release_alpha = expf( -1.0f / (sample_rate * 0.001f * release_t) );
}

void process_envelope_follower(envelope_follower* e_fol, float sample) {

	float level = fabsf(sample);
	float attack = e_fol->attack_alpha;
	float release = e_fol->release_alpha;
	float state = e_fol->state;

	// calculate new state
	if (level > state) {
		//adjust state with attack coefficient
		state = attack * state + (1.0f - attack) * level;
	}
	else {
		//adjust state with release coefficient
		state = release * state + (1.0f - release) * level;
	}

	//update the envelope state
	e_fol->state = state;
}

void set_env_attack(envelope_follower* e_fol, float new_attack_time, int sample_rate) {
	new_attack_time = fmaxf(new_attack_time, 0.1f);
	e_fol->attack_alpha = expf(-1.0f / (new_attack_time * 0.001f * sample_rate));
}

void set_env_release(envelope_follower* e_fol, float new_release_time, int sample_rate) {
	new_release_time = fmaxf(new_release_time, 0.1f);
	e_fol->release_alpha = expf(-1.0f / (new_release_time * 0.001f * sample_rate));
}


// smoother
void smoother_init(smoother* sm, float init_value, float attack_ms, int sample_rate) {

	sm->state = init_value;
	set_smoother_attack(sm, attack_ms, sample_rate);
}

void process_smoother(smoother* sm, float target_value) {

	float gap;
	// if the state is already right, return
	if (sm->state == target_value) {
		return;
	}

	// move towards the target value
	sm->state = sm->state + (target_value - sm->state) * sm->complement_coeff;
	gap = sm->state - target_value;
	// once we're within epsilon, just jump the last bit
	if ( fabsf(gap) <= SMTHER_EPSILON ) {
		sm->state = target_value;
	}
}

void set_smoother_attack(smoother* sm, float attack_ms, int sample_rate) {

	if(attack_ms <= 0) {
		fprintf(stderr, "smoother attack time must be > 0\n");
	}

	sm->attack_ms = attack_ms;
	sm->attack_alpha = expf(-1.0f / (attack_ms * 0.001f * sample_rate));
	
	sm->complement_coeff = 1.0f - sm->attack_alpha; 
}

// Ring Buffer
int r_buffer_init(ring_buffer* r_buffer, plat_mem_kind m_kind, unsigned int size) {

	if (size < 2) {
		fprintf(stderr, "ring_buffer size must be 2 or greater\n");
		r_buffer->r_buffer = NULL;
		return 1;
	}
	if ((size & (size - 1)) != 0) {
		fprintf(stderr, "ring_buffer size must be a power of 2\n");
		r_buffer->r_buffer = NULL;
		return 1;
	}

	//r_buffer->r_buffer = calloc(size, sizeof(float));
	r_buffer->r_buffer = plat_alloc(m_kind, size * sizeof(float));

	if(r_buffer->r_buffer == NULL) {
		fprintf(stderr, "ring_buffer allocation failure\n");
		r_buffer->r_buffer = NULL;		
		return 1;
	}

	r_buffer->write_head = 0;
	r_buffer->read_head = 0;
	r_buffer->size = size;
	r_buffer->mask = size - 1;

	return 0;
}

void r_buffer_free(ring_buffer* buffer) {
	
	plat_free(buffer->r_buffer, buffer->size * sizeof(float));	// the same byte count r_buffer_init asked for
	buffer->r_buffer = NULL;									// a second free is now harmless
}

float r_buffer_read(ring_buffer* buffer) {

	int read = buffer->read_head;
	float sample = buffer->r_buffer[read];

	read++;
	read = read & buffer->mask;
	buffer->read_head = read;

	return sample;
}

float r_buffer_read_index(ring_buffer* buffer, int index) {

	float sample;
	index = index & buffer->mask;
	sample = buffer->r_buffer[index];

	return sample;
}

void r_buffer_read_block(ring_buffer* buffer, int num_samples, float* out_buf) {

	for (int i = 0; i < num_samples; i++) {

		out_buf[i] = r_buffer_read(buffer);
	}
}

void r_buffer_read_delayed_bloc(ring_buffer* buffer, int num_samples, float* out_buf, int delay_in_samples) {

	//unsigned int read_index = wrap_index(buffer->write_head, (-1 * delay_in_samples), buffer->mask);			 r_buffer_read_index already handles the wrap
	unsigned int read_index = buffer->write_head - delay_in_samples;

	for (int i = 0; i < num_samples; i++) {
	
		out_buf[i] = r_buffer_read_index(buffer, read_index++);
	}

}

void r_buffer_write(ring_buffer* buffer, float sample) {

	int write = buffer->write_head;
	buffer->r_buffer[write] = sample;

	write++;
	write = write & buffer->mask;
	buffer->write_head = write;
}

void r_buffer_write_block(ring_buffer* buffer, int num_samples, float* input) {

	for(int i = 0; i < num_samples; i++) {

		r_buffer_write(buffer, input[i]);
	}
}

float r_buffer_write_index(ring_buffer* buffer, int index, float sample) {

	index = index & buffer->mask;

	buffer->r_buffer[index] = sample;
	return sample;
}

unsigned int wrap_index(unsigned int current_index, int index_mod, unsigned int mask) {

	unsigned int new_index = current_index + index_mod;
	new_index = new_index & mask;

	return new_index;
}


// allpass filters
int allpass_init(allpass_filter* apf, plat_mem_kind m_kind, unsigned int length_ms, unsigned int dl_length, int sample_rate, float gain) {

	int rb_create = 1;
	float s_rate = (float)sample_rate;

	apf->ap_buffer.r_buffer = NULL;					// in case init fails below

	apf->ap_delay_ms = length_ms;
	apf->ap_delay_samples = lroundf(length_ms * (s_rate / 1000.0f));
	apf->ap_gain = gain;

	if (apf->ap_delay_samples < 1 || apf->ap_delay_samples > dl_length) {
		return 1;
	}
	
	rb_create =  r_buffer_init(&apf->ap_buffer, m_kind, dl_length);
	
	return rb_create;
}

void allpass_free(allpass_filter* apf) {
	
	r_buffer_free(&apf->ap_buffer);
}

float process_allpass(allpass_filter* apf, float sample) {

	float feedback, feedforward, output;
	float delayed_sample, sample_scratch;

	// read from the delay line 
	delayed_sample = r_buffer_read_index(&apf->ap_buffer, (apf->ap_buffer.write_head - apf->ap_delay_samples) );
	
	// apply gain and invert the signal
	feedforward = sample * (-1.0f * apf->ap_gain);
	
	// computer the output
	output = delayed_sample + feedforward;
	
	// computer the feedback, and write to the rign buffer
	feedback = output * apf->ap_gain;
	sample_scratch = sample + feedback;
	
	r_buffer_write(&apf->ap_buffer, sample_scratch);
	
	return output;

	// r_buffer_write writes on sample from the current write index, then increments
	// r_buffer_read_index reads a specific index, so I can
	// read from the current write index minus the delay time in samples
	// and then write to the ring buffer as needed.
}

void ap_update_gain(allpass_filter* apf, float gain) {

	apf->ap_gain = gain;
}

// comb filters
int verb_comb_init(verb_comb_filter* vcf, plat_mem_kind m_kind, unsigned int length_ms, unsigned int dl_length, int sample_rate, float lpf_centre, float gain) {

	int rb_create = 1;
	float s_rate = (float)sample_rate;

	vcf->vc_delay_ms = length_ms;
	vcf->vc_delay_samples = lroundf(length_ms * (s_rate / 1000.0f));
	vcf->comb_gain = gain;

	vcf->lpf = op_new(OP_LOWPASS, lpf_centre, UNITY_GAIN, sample_rate);
	if (vcf->vc_delay_samples < 1 || vcf->vc_delay_samples > dl_length || vcf->lpf == NULL) {
		return 1;
	}

	rb_create = r_buffer_init(&vcf->vc_buffer, m_kind, dl_length);

	return rb_create;
}

void verb_comb_free(verb_comb_filter* vcf) {
	
	r_buffer_free(&vcf->vc_buffer);
	op_destroy(vcf->lpf);
}

float process_verb_comb(verb_comb_filter* vcf, float sample) {

	float output, feedback, sample_scratch;

	// read from the delay line
	output = r_buffer_read_index(&vcf->vc_buffer, (vcf->vc_buffer.write_head - vcf->vc_delay_samples) );
	feedback = output;

	// process the feedback
	feedback = op_process(vcf->lpf, feedback);
	feedback = feedback * vcf->comb_gain;

	// sum the input sample with the feedback, and write to the delay line
	sample_scratch = sample + feedback;
	r_buffer_write(&vcf->vc_buffer, sample_scratch);

	return output;
}

void verb_comb_update_gain(verb_comb_filter* vcf, float gain) {

	vcf->comb_gain = gain;
}


// Upsampling and Downsampling
void upsample(float* input_buf, int buffer_size, float* upsample_buf, int upsample_factor) {
	
	int i = 0, j = 0;
	while (i < buffer_size) {

		upsample_buf[j] = input_buf[i];
		j++;

		int k = 1;
		while (k < upsample_factor) {

			upsample_buf[j] = 0;
			j++;
			k++;
		}
		
		i++;
	}
}

void downsample_mono(float* upsampled_buf, int upsample_factor, float* output_buf, int buffer_size) {

	int i = 0, j = 0; 							//up_size = buffer_size * upsample_factor;
	while (i < buffer_size) {

		output_buf[i] = upsampled_buf[j];
		i++;
		j = j + upsample_factor;
	}
}

void downsample_stereo(float* upsampled_buf, int upsample_factor, float* output_buf, int buffer_size) {

	int i = 0, j = 0; 							//up_size = buffer_size * upsample_factor;
	while (i < (buffer_size*2)) {

		output_buf[i++] = upsampled_buf[j];
		output_buf[i++] = upsampled_buf[j];
		j = j + upsample_factor;
	}
}


// Alias filtering(and image filtering)
biquad* alias_init(int upsample_factor, int sample_rate) {
	
	int oversampled_rate = sample_rate * upsample_factor;
	biquad* alias_filter = bq_new(LOWPASS, ALIAS_CUTOFF, BUTTERWORTH_Q, UNITY_GAIN, oversampled_rate);
	return alias_filter;
}

void alias_free(biquad* alias_filter) {
	bq_destroy(alias_filter);
}
//runs the upsampled buffer through a low pass filter configured for anti-aliasing
void alias_filter_process(biquad* alias_filter, int buffer_size, float* upsampled_buffer, int upsample_factor) {

	for(int i = 0; i < (buffer_size * upsample_factor); i++) {
		//printf("Filter loop: %d\n", i);
		upsampled_buffer[i] = bq_process(alias_filter, upsampled_buffer[i]);
	}
}
//runs the upsampled buffer through a low pass filter configured for anti-aliasing, then applies gain compensation
void alias_filter_process_gc(biquad* alias_filter, int buffer_size, float* upsampled_buffer, int upsample_factor) {

	for(int i = 0; i < (buffer_size * upsample_factor); i++) {
		//printf("Filter loop: %d\n", i);
		float filtered_sample = bq_process(alias_filter, upsampled_buffer[i]);

		//compensate gain
		upsampled_buffer[i] = filtered_sample * upsample_factor;
	}
}


// More robust imaging and aliasing filters
void ai_aa_filter_init(ai_aa_filter* filter, int oversample_rate, int sample_rate) {

	float q_vals[NUM_AIAA_FILTERS] = AI_AA_Q_VALUES;
	
	filter->num_filters = NUM_AIAA_FILTERS;
	filter->sample_rate = oversample_rate * sample_rate;
	
	for(int i = 0; i < NUM_AIAA_FILTERS; i++) {

		filter->filters[i] = bq_new(LOWPASS, 15000, q_vals[i], UNITY_GAIN, filter->sample_rate);
	}
	
}

void ai_aa_filter_free(ai_aa_filter* filter) {

	for(int i = 0; i < NUM_AIAA_FILTERS; i++) {
	
		bq_destroy(filter->filters[i]);
	}
}

float process_aiaa_filter(ai_aa_filter* filter, float sample) {

	for (int i = 0; i < filter->num_filters; i++) {
		sample = bq_process(filter->filters[i], sample);
	}
	return sample;
}

// Low frequency oscillator functions
void low_freq_oscillator_init(low_freq_oscillator* lfo, float rate_Hz, int sample_rate) {

	lfo->phase = 0.0f;
	lfo->phi_increment = rate_Hz / sample_rate;
}

float process_lfo(low_freq_oscillator* lfo) {

	float out;
	out = sinf(lfo->phase * (float)TWO_PI);

	lfo->phase = lfo->phase + lfo->phi_increment;
	if (lfo->phase >= 1.0f) {
		lfo->phase = lfo->phase - 1.0f;
	}

	return out;
}

void set_lfo_rate(low_freq_oscillator* lfo, float rate_Hz, int sample_rate) {

	lfo->phi_increment = rate_Hz / sample_rate;
}


// Helper functions

// linear_to_log is not a very good name for this. what it actually does it:
// convert one range of values to another range of values using an exponential curve.
float convert_to_range_exp(float linear_val, float min, float max) {
    
	return min * powf(max / min, linear_val);
}

float convert_to_range(float value, float min, float max) {

	float new_range;
	new_range = value * (max - min) + min;
	return new_range;
}
float convert_to_rotary(float control_sig, int num_positions) {

	float new_sig = roundf(control_sig * (num_positions - 1));

	return new_sig + 1;
}

float linear_gain_to_decibels(float linear) {

	if(linear <= 0) {
		linear = minus_60dB;
	}

	float decibels = 20.0f * log10f(linear);
	return decibels;
}

float linear_interpolate(float fractional_index, float sample1, float sample2) {

	float fraction, whole, difference;

	if (fractional_index < 0) {
		return sample1;
	}

	whole = floorf(fractional_index);
	fraction = fractional_index - whole;
	difference = 1 - fraction;

	return (sample1 * difference) + (sample2 * fraction);
}