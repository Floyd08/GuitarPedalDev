#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dr_wav.h"
#include "effect_registry.h"
#include "fx_chain.h"

#define	SAMPLE_RATE			48000
#define BUFFER_SIZE			128
#define INPUT_CHANNELS		1

int write_results_file(const float* sample_array, const char* output_path, drwav_uint64 frames);
float* read_test_file(const char* input_path, drwav_uint64* frames);

int passthrough(const char* input_path, const char* output_path);
int render_effect(const char* input_path, const char* output_path, const char* module_name);
static effects_engine* create_engine(const fx_reg* entry);
static void destroy_engine(effects_engine* engine);
static int render_samples(effects_engine* engine, const float* samples, drwav_uint64 frames, const char* output_path);
static int process_and_write(effects_engine* engine, float* in_buf, float* out_buf, drwav_uint64 padded_frames, drwav_uint64 frames, const char* output_path);

int main(int argc, char *argv[]) {

	int process_err;

	if (argc == 2 && strcmp(argv[1], "--list") == 0) {
		
		for (int i = 0; i < fx_registry_count; i++) {
        	
			printf("%s\n", fx_registry[i].name);
    	}
		return 0;
	}
	

	if (argc != 4) {
        fprintf(stderr, "usage: render <input.wav> <output.wav> <effect> | render --list\n");
        return 2;
    }
	const char* input_path = argv[1];
	const char* output_path = argv[2];

	//process_err = passthrough(input_path, output_path);
	process_err = render_effect(input_path, output_path, argv[3]);
	if (process_err == 2) {
		return 2;			// effect not found
	}
	if (process_err != 0) {
		fprintf(stderr, "error: output rendering failed\n");
		return 1;
	}

	return 0;
}

int write_results_file(const float* sample_array, const char* output_path, drwav_uint64 frames) {

	drwav_data_format dr_format;

	dr_format.container = drwav_container_riff;
	dr_format.format = DR_WAVE_FORMAT_IEEE_FLOAT;
	dr_format.channels = 1;
	dr_format.sampleRate = SAMPLE_RATE;
	dr_format.bitsPerSample = 32;

	drwav new_wav;
	if (!drwav_init_file_write(&new_wav, output_path, &dr_format, NULL)) {
		
        fprintf(stderr, "error: could not open '%s' to write\n", output_path);
        return 1;
    }

	drwav_uint64 written = drwav_write_pcm_frames(&new_wav, frames, sample_array);
	if (written != frames) {
    	fprintf(stderr, "error: could not write to open file: '%s'\n", output_path);
		drwav_uninit(&new_wav);
		return 1;
	}

	if (drwav_uninit(&new_wav) != DRWAV_SUCCESS) {
		fprintf(stderr, "error: could not finish writing '%s'\n", output_path);
		return 1;
	}

	return 0;
}

float* read_test_file(const char* input_path, drwav_uint64* frames) {

	unsigned int channels;
    unsigned int sample_rate;
	float* sample_array = drwav_open_file_and_read_pcm_frames_f32(input_path, &channels, &sample_rate, frames, NULL);

	if (sample_array == NULL) {
        fprintf(stderr, "error: could not read '%s'\n", input_path);
        return NULL;
    }

	if (channels != INPUT_CHANNELS || sample_rate != SAMPLE_RATE) {
        
		fprintf(stderr, "error: '%s' is %u channels at %u Hz; expected mono at 48000 Hz\n", input_path, channels, sample_rate);
        drwav_free(sample_array, NULL);
        return NULL;
    }

	return sample_array;
}

int passthrough(const char* input_path, const char* output_path) {

	drwav_uint64 frames;
	float* sample_array;
	int write_check;

	sample_array = read_test_file(input_path, &frames);
	if (sample_array == NULL) {
		return 1;
	}

	write_check = write_results_file(sample_array, output_path, frames);
	if (write_check != 0) {

		fprintf(stderr, "write to output '%s' failed\n", output_path);
		drwav_free(sample_array, NULL);
		return 1;
	}

	drwav_free(sample_array, NULL);

	return 0;
}

int render_effect(const char* input_path, const char* output_path, const char* module_name) {

	drwav_uint64 frames;
	int result = 1;

	// find the effect before doing any work, so a typo fails fast
	const fx_reg* entry = fx_registry_find(module_name);
	if (entry == NULL) {

		fprintf(stderr, "error: unknown effect '%s'. Available effects:\n", module_name);
		for (int i = 0; i < fx_registry_count; i++) {
			fprintf(stderr, "  %s\n", fx_registry[i].name);
		}
		return 2;
	}

	// open the file
	float* sample_array = read_test_file(input_path, &frames);
	if (sample_array == NULL) {
		return 1;
	}

	effects_engine* engine = create_engine(entry);
	if (engine == NULL) {
		fprintf(stderr, "error: could not create effect '%s'\n", module_name);
	}
	else {
		result = render_samples(engine, sample_array, frames, output_path);
	}

	destroy_engine(engine);
	drwav_free(sample_array, NULL);

	return result;
}

// Allocates and builds an engine from its registry entry. Returns NULL on failure
static effects_engine* create_engine(const fx_reg* entry) {

	effects_engine* engine = calloc(1, entry->size);
	if (engine == NULL) {
		return NULL;
	}

	entry->start_the_func(engine, SAMPLE_RATE, BUFFER_SIZE);
	engine->bypass = ON;												// engines start switched off

	return engine;
}

// Frees what the engine owns, then the engine itself.
static void destroy_engine(effects_engine* engine) {

	if (engine == NULL) {
		return;
	}
	
	if (engine->freedom != NULL) {							// NULL if init failed partway
		engine->freedom(engine);
	}
	
	free(engine);
}

// Owns the padded work buffers
static int render_samples(effects_engine* engine, const float* samples, drwav_uint64 frames, const char* output_path) {

	int result = 1;

	// round up to a whole number of blocks, then calloc zeroes the padding
	drwav_uint64 padded_frames = ((frames + BUFFER_SIZE - 1) / BUFFER_SIZE) * BUFFER_SIZE;
	float* in_buf = calloc(padded_frames, sizeof(float));
	float* out_buf = calloc(padded_frames, sizeof(float));

	if (in_buf == NULL || out_buf == NULL) {

		fprintf(stderr, "error: out of memory\n");
	}
	else {

		memcpy(in_buf, samples, frames * sizeof(float));
		result = process_and_write(engine, in_buf, out_buf, padded_frames, frames, output_path);
	}

	free(out_buf);											// free(NULL) does nothing, so this is safe either way
	free(in_buf);

	return result;
}

static int process_and_write(effects_engine* engine, float* in_buf, float* out_buf, drwav_uint64 padded_frames, drwav_uint64 frames, const char* output_path) {

	fx_chain chain;
	fx_chain_init(&chain);

	if (fx_chain_append(&chain, engine, engine->prcs) != 0) {	// refuses a NULL process function

		fprintf(stderr, "error: could not add '%s' to the chain (does its init set prcs?)\n", engine->name);
		return 1;
	}

	// loop over the buffer length, and process the file through the effect
	for (drwav_uint64 offset = 0; offset < padded_frames; offset += BUFFER_SIZE) {
		process_fx_chain(&chain, in_buf + offset, out_buf + offset, BUFFER_SIZE);
	}

	// write only the real frames; the padding stays behind
	if (write_results_file(out_buf, output_path, frames) != 0) {

		fprintf(stderr, "error: write to output '%s' failed\n", output_path);
		return 1;
	}

	return 0;
}


