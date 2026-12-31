#include "Biquad.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "plat_alloc.h"

#ifndef M_PI
#define M_PI (3.141592654)
#endif

// Returns 1 if a filter can be built from these settings, or prints an error and returns 0.
// Written as !(x > 0) so that NaN is rejected too.
static int bq_settings_valid(int filter_type, float frequency, float Q, int sample_rate){

	if (!(frequency > 0.0f && frequency < sample_rate / 2.0f)){
		printf("Error: frequency must be between 0 and Nyquist\n");
		return 0;
	}

	// The shelves have a fixed slope and don't use Q, so any value is fine for them
	if (filter_type != LOWSHELF && filter_type != HIGHSHELF && !(Q > 0.0f)){
		printf("Error: Q must be greater than 0\n");
		return 0;
	}

	return 1;
}

biquad* bq_new(int filter_type, float frequency, float Q, float dbGain, int sample_rate){

	if (!bq_settings_valid(filter_type, frequency, Q, sample_rate)){
		return NULL;
	}

	biquad* tmp = plat_alloc(PLAT_MEM_FAST, sizeof(biquad));
	
	if (tmp == NULL){
		printf("Error while allocating memory for biquad");
		return tmp;
	}

	// Calculate helper variables for generating 'a' and 'b' coefficients
	float A = powf(10.0f, dbGain / 40.0f); //convert to db
    float omega = 2.0f * (float)M_PI * frequency / sample_rate;
    float sn = sinf(omega);
    float cs = cosf(omega);
    float alpha = sn / (2.0f * Q);
    float beta = sqrtf(A + A);

	// Load 'a' and 'b' coefficients into tmp biquad
	bq_load_coefficients(tmp, filter_type, A, omega, sn, cs, alpha, beta);

	//Scale coeffs to a0
	tmp->a1 /= (tmp->a0);
	tmp->a2 /= (tmp->a0);
	tmp->b0 /= (tmp->a0);
	tmp->b1 /= (tmp->a0);
	tmp->b2 /= (tmp->a0);

	// Load rest of data -------------- not strictly necessary needed with the changes to mem allocation
	tmp->prev_input_1 = 0.0f;
	tmp->prev_input_2 = 0.0f;
	tmp->prev_output_1 = 0.0f;
	tmp->prev_output_2 = 0.0f;

	return tmp;
}

void bq_update(biquad* filter, int filter_type, float frequency, float Q, float dbGain, int sample_rate) {

	biquad* tmp = filter;
	
	if (tmp == NULL){
		printf("Given filter was not initialized\n");
		return;
	}

	// Leave the filter as it was if the new settings are invalid
	if (!bq_settings_valid(filter_type, frequency, Q, sample_rate)){
		return;
	}

	// Calculate helper variables for
	// generating 'a' and 'b' coefficients
	float A = powf(10.0f, dbGain / 40.0f); 				//convert to db
    float omega = 2.0f * (float)M_PI * frequency / sample_rate;
    float sn = sinf(omega);
    float cs = cosf(omega);
    float alpha = sn / (2.0f * Q);
    float beta = sqrtf(A + A);
	
	// Load 'a' and 'b' coefficients
	// into tmp biquad
	
	bq_load_coefficients(tmp, filter_type, A, omega, sn, cs, alpha, beta);
	
	tmp->a1 /= (tmp->a0);
	tmp->a2 /= (tmp->a0);
	tmp->b0 /= (tmp->a0);
	tmp->b1 /= (tmp->a0);
	tmp->b2 /= (tmp->a0);
}

float bq_process(biquad* bq, float input) {

	if(bq == NULL) {
        fprintf(stderr, "biquad filter pointer was null\n");
        return input;
    }

	float output = 	(bq->b0 * input) +
					(bq->b1 * bq->prev_input_1) +
					(bq->b2 * bq->prev_input_2) -
					(bq->a1 * bq->prev_output_1) -
					(bq->a2 * bq->prev_output_2);

	bq->prev_input_2 = bq->prev_input_1;
	bq->prev_input_1 = input;
	bq->prev_output_2 = bq->prev_output_1;
	bq->prev_output_1 = output;
	
	return output;
}

void bq_destroy(biquad* bq){
	
	plat_free(bq, sizeof(biquad));
}

void bq_print_info(biquad* bq){
	printf("A0: %.8f\n",bq->a0);
	printf("A1: %.8f\n",bq->a1);
	printf("A2: %.8f\n",bq->a2);
	printf("B0: %.8f\n",bq->b0);
	printf("B1: %.8f\n",bq->b1);
	printf("B2: %.8f\n",bq->b2);
	printf("TYPE: %s\n",bq->type);
	printf("Last input: %.8f\n",bq->prev_input_1);
	printf("Second to last input: %.8f\n",bq->prev_input_2);
	printf("Last output: %.8f\n",bq->prev_output_1);
	printf("Second to last output: %.8f\n",bq->prev_output_2);
}

void bq_load_coefficients(biquad* bq, int filter_type, float A, float omega,
						float sn, float cs, float alpha, float beta) {
	
	(void) omega;

	switch (filter_type){
		case LOWPASS:
			bq->b0 = (1.0f - cs) / 2.0f;
			bq->b1 = 1.0f - cs;
			bq->b2 = (1.0f - cs) / 2.0f;
			bq->a0 = 1.0f + alpha;
			bq->a1 = -2.0f * cs;
			bq->a2 = 1.0f - alpha;
			bq->type = "LOWPASS";
			break;

		case HIGHPASS:
			bq->b0 = (1.0f + cs) / 2.0f;
			bq->b1 = -(1.0f + cs);
			bq->b2 = (1.0f + cs) / 2.0f;
			bq->a0 = 1.0f + alpha;
			bq->a1 = -2.0f * cs;
			bq->a2 = 1.0f - alpha;
			bq->type = "HIGHPASS";
			break;

		case BANDPASS:
			bq->b0 = alpha;
			bq->b1 = 0.0f;
			bq->b2 = -alpha;
			bq->a0 = 1.0f + alpha;
			bq->a1 = -2.0f * cs;
			bq->a2 = 1.0f - alpha;
			bq->type = "BANDPASS";
			break;
		
		case NOTCH:
			bq->b0 = 1.0f;
    		bq->b1 = -2.0f * cs;
    		bq->b2 = 1.0f;
    		bq->a0 = 1.0f + alpha;
    		bq->a1 = -2.0f * cs;
    		bq->a2 = 1.0f - alpha;
    		bq->type = "NOTCH";
			break;
		
		case PEAK:
			bq->b0 = 1.0f + (alpha * A);
    		bq->b1 = -2.0f * cs;
    		bq->b2 = 1.0f - (alpha * A);
    		bq->a0 = 1.0f + (alpha /A);
    		bq->a1 = -2.0f * cs;
    		bq->a2 = 1.0f - (alpha /A);
    		bq->type = "PEAK";
			break;
		
		case LOWSHELF:
			bq->b0 = A * ((A + 1.0f) - (A - 1.0f) * cs + beta * sn);
    		bq->b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs);
    		bq->b2 = A * ((A + 1.0f) - (A - 1.0f) * cs - beta * sn);
    		bq->a0 = (A + 1.0f) + (A - 1.0f) * cs + beta * sn;
    		bq->a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cs);
    		bq->a2 = (A + 1.0f) + (A - 1.0f) * cs - beta * sn;
    		bq->type = "LOWSHELF";
			break;
		
		case HIGHSHELF:
			bq->b0 = A * ((A + 1.0f) + (A - 1.0f) * cs + beta * sn);
    		bq->b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs);
    		bq->b2 = A * ((A + 1.0f) + (A - 1.0f) * cs - beta * sn);
    		bq->a0 = (A + 1.0f) - (A - 1.0f) * cs + beta * sn;
    		bq->a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cs);
    		bq->a2 = (A + 1.0f) - (A - 1.0f) * cs - beta * sn;
    		bq->type = "HIGHSHELF";
			break;

		case ALLPASS:
			bq->b0 = 1.0f - alpha;
			bq->b1 = -2.0f * cs;
			bq->b2 = 1.0f + alpha;
			bq->a0 = 1.0f + alpha;
			bq->a1 = -2.0f * cs;
			bq->a2 = 1.0f - alpha;
			bq->type = "ALLPASS";
			break;

		default:						// pass-through
			bq->b0 = 1.0f;
			bq->b1 = 0.0f;
			bq->b2 = 0.0f;
			bq->a0 = 1.0f;
			bq->a1 = 0.0f;
			bq->a2 = 0.0f;
			bq->type = "UNKNOWN";
			break;
	}
}