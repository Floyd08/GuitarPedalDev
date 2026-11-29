#include <stdio.h>
#include "dr_wav.h"

#define	SAMPLE_RATE			48000
#define BUFFER_SIZE			128
#define INPUT_CHANNELS		1

int write_results_file(const float* sample_array, const char* output_path, drwav_uint64 frames);
float* read_test_file(const char* input_path, drwav_uint64* frames);

int passthrough(const char* input_path, const char* output_path);

int main(int argc, char *argv[]) {

	int process_err;

	if (argc != 3) {
        fprintf(stderr, "usage: render <input.wav> <output.wav>\n");
        return 2;
    }
	const char* input_path = argv[1];
	const char* output_path = argv[2];

	process_err = passthrough(input_path, output_path);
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

