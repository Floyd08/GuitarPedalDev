#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>
#include <windows.h>
#include <portaudio.h>
#include <pa_asio.h>
#include "pedal_processor.h"
#include "fx_chain.h"
#include "control_def.h"
#include "ui_listener.h"
#include "scope_tap.h"
#include "dsp_tools.h"
#include "test_signals.h"
#include "metrics.h"
#include "metrics_reporter.h"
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

// #define UPDATE_INTERVAL         6                   // The number of controls that are checked and possibly updated per callback cycle

static int list_detected_audio_devices();
static void print_device_info(PaDeviceIndex index, const PaDeviceInfo *info);

//global arrays, to cache the current value of effects parameters, and the pointers needed to update them.
smoother current_params[MAX_CONTROLS];
float update_params[MAX_CONTROLS];
param_update update_funcs[MAX_CONTROLS];
effects_engine* e_points[MAX_CONTROLS];

// control_index holds the last index of current_params checked for a change from the UI.
// a loop in callback checks UPDATE_INTERVAL cached parameters against that same index in update_params
int control_index = 0;
float input_scratch[FRAMES_PER_BUFFER];

//For measuring latency
callback_metrics metrics;
LARGE_INTEGER freq;

static int callback(const void *input, void *output, unsigned long frame_count, const PaStreamCallbackTimeInfo *time_info, PaStreamCallbackFlags status_flags, void *user_data) {
    
    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);

    // if (status_flags & (paInputUnderflow | paInputOverflow | paOutputUnderflow | paOutputOverflow)) {
    //     fprintf(stderr, "Glitch flags set! flags=0x%lx\n", (unsigned long)status_flags);
    // }

    //Read atomic variables - these values are set by UI components.
    float display_value;                                                                    // sent back to the UI for the control panel display 
    int ctrl_count = get_control_count();
    // for (int i = 0; i < UPDATE_INTERVAL; i++) {
    for (int i = 0; i < ctrl_count; i++) {                   

        update_params[control_index] = get_control(control_index);

        if (update_params[control_index] != current_params[control_index].state) {

            param_update func = get_control_func(control_index);

            process_smoother(&current_params[control_index], update_params[control_index]);
            display_value = func(e_points[control_index], current_params[control_index].state);

            set_display_value(control_index, display_value);
        }

        if (control_index == ctrl_count - 1) {                              // max controls is 64, but we don't intialize 64 indices, only ctrl_count indices
            control_index = 0;                                              // so we wrap around when control_index would exceed ctrl_count
        }
        else {
            control_index++;
        }
    }
    
	const float *in = (const float *)input;
    // float* in = (float*)input;
    float* out = (float*)output;

    fx_chain* chain = (fx_chain*)user_data;

    if (in == NULL) {
        memset(input_scratch, 0, FRAMES_PER_BUFFER * sizeof(float));
    }
    else {
        memcpy(input_scratch, in, FRAMES_PER_BUFFER * sizeof(float) );
    }
    
    //process the entire input buffer
    //passthrough_buffer(FRAMES_PER_BUFFER, in, out);

    // scope_test_signal(input_scratch, FRAMES_PER_BUFFER);
    test_signal_process(input_scratch, FRAMES_PER_BUFFER);
    scope_write(SCOPE_CH_A, input_scratch, FRAMES_PER_BUFFER);       // dry input signal

    process_fx_chain(chain, input_scratch, out, FRAMES_PER_BUFFER);

    scope_write(SCOPE_CH_B, out, FRAMES_PER_BUFFER);      // wet output signal
    mono_to_stereo(out, FRAMES_PER_BUFFER);

    //Measures Latency
    // QueryPerformanceCounter(&end);
    // double ms = (double)(end.QuadPart - start.QuadPart) * 1000.0 / freq.QuadPart;
    // double budget_ms = (double)frame_count / SAMPLE_RATE * 1000.0;
    

    // static int print_counter = 0;
    // static double worst_ms = 0.0;
    // if (ms > worst_ms) worst_ms = ms;

    // if (print_counter++ % 200 == 0) {
    //     fprintf(stderr, "callback took %.3f ms (worst so far: %.3f ms, budget: %.3f ms)\n",
    //             ms, worst_ms, budget_ms);
    // }
    uint32_t clbk_us, underflows = 0, overflows = 0;

    QueryPerformanceCounter(&end);

    clbk_us = (uint32_t)((end.QuadPart - start.QuadPart) * 1000000 / freq.QuadPart);
    if (status_flags & (paInputUnderflow | paOutputUnderflow)) {
        underflows = 1;
    }
    if (status_flags & (paInputOverflow | paOutputOverflow)) {
        overflows = 1;
    }
    update_clbk_metrics(&metrics, clbk_us, underflows, overflows);

	return paContinue;
}

static PaDeviceIndex find_device_by_name_and_api(const char *name_substring, int want_input, PaHostApiTypeId api_type) {

    int num_devices = Pa_GetDeviceCount();
    for (int i = 0; i < num_devices; i++) {
        
		const PaDeviceInfo *info = Pa_GetDeviceInfo(i);
        if (!info) continue;

        const PaHostApiInfo *host = Pa_GetHostApiInfo(info->hostApi);
        if (!host || host->type != api_type) continue;
        if (want_input && info->maxInputChannels <= 0) continue;
        if (!want_input && info->maxOutputChannels <= 0) continue;
        if (strstr(info->name, name_substring) != NULL) return i;
    }
    return paNoDevice;
}

int main(int argc, char *argv[]) {
	
    PaError err = Pa_Initialize();
    if (err != paNoError) {
        fprintf(stderr, "Pa_Initialize failed: %s\n", Pa_GetErrorText(err));
        return 1;
    }

    PaDeviceIndex m2_in = paNoDevice;
    PaDeviceIndex m2_out = paNoDevice;

    if (argc != 2 && argc != 3) {
        printf("usage: pedal_processor <device name> | <input device name> <output device name> )\n");
        printf("(be sure to enclose the device name in quotations if it has spaces\n");
        
        printf("would you like a list of detected Audio devices(y/n)?\n");
        char c = getchar(); 
        
        if(c == 'y' || c == 'Y') {
            list_detected_audio_devices();
        }
        else {
            printf("fine, be that way\n");
        }

        return 1;
    }
    else if (argc == 2) {
        
        m2_in = find_device_by_name_and_api(argv[1], 1, paASIO);
        m2_out = find_device_by_name_and_api(argv[1], 0, paASIO);
    }
    else {

        m2_in = find_device_by_name_and_api(argv[1], 1, paASIO);
        m2_out = find_device_by_name_and_api(argv[2], 0, paASIO);
    }

	/* Force ASIO specifically, rather than trusting the default device */
    // PaDeviceIndex m2_in = find_device_by_name_and_api("MOTU M Series", 1, paASIO);
    // PaDeviceIndex m2_out = find_device_by_name_and_api("MOTU M Series", 0, paASIO);
    

    if (m2_in == paNoDevice || m2_out == paNoDevice) {
        // fprintf(stderr, "Could not find M2 under ASIO host API.\n");
        fprintf(stderr, "Could not find specified Audio Device.\n");
        Pa_Terminate();
        return 1;
    }

    // const PaDeviceInfo *in_info = Pa_GetDeviceInfo(m2_in);
    // const PaDeviceInfo *out_info = Pa_GetDeviceInfo(m2_out);

    PaStreamParameters in_params = {
        .device = m2_in,
        .channelCount = NUM_IN_CHANNELS,
        .sampleFormat = paFloat32,
        .suggestedLatency = (double)FRAMES_PER_BUFFER / SAMPLE_RATE,
        // .suggestedLatency = in_info->defaultLowInputLatency,
    };
    PaStreamParameters out_params = {
        .device = m2_out,
        .channelCount = NUM_OUT_CHANNELS,
        .sampleFormat = paFloat32,
        .suggestedLatency = (double)FRAMES_PER_BUFFER / SAMPLE_RATE,
        // .suggestedLatency = out_info->defaultLowOutputLatency,
    };

    //Initialize effect or filter parameters

    fx_chain chain;
    fx_chain_init(&chain);

    int build_err;
    build_err = build_dflt_signal_config(&chain, SAMPLE_RATE, FRAMES_PER_BUFFER);
    if (build_err != 0) {
        fprintf(stderr, "Effects chain initialization failed\n");
        return 1;
    }

    // // Initialize model objects
    // compressor_engine c_engine;
    // compressor_init(&c_engine, SAMPLE_RATE);
    // gain_engine g_engine;
    // build_fav_distort_1(&g_engine, SAMPLE_RATE, FRAMES_PER_BUFFER);
    // // stage_testing(&g_engine, SAMPLE_RATE, FRAMES_PER_BUFFER);
    // EQ_engine eq_engine;
    // EQ_init(&eq_engine, SAMPLE_RATE);
    // delay_engine dl_engine;
    // delay_engine_init(&dl_engine, SAMPLE_RATE, FRAMES_PER_BUFFER);
    // bit_engine b_engine;
    // bitcrush_init(&b_engine, SAMPLE_RATE);
    // // series_ap_reverb_engine r_engine;
    // // series_ap_reverb_engine_init(&r_engine, SAMPLE_RATE);
    // freeverb_reverb_engine r_engine;
    // freeverb_reverb_engine_init(&r_engine, SAMPLE_RATE);
    // // chorus_modulation_engine m_engine;
    // // chorus_modulation_init(&m_engine, SAMPLE_RATE);
    // // flanger_modulation_engine m_engine;
    // // flanger_modulation_init(&m_engine, SAMPLE_RATE);
    // phaser_modulation_engine m_engine;
    // phaser_modulation_init(&m_engine, SAMPLE_RATE);
    // tremolo_amplitude_engine a_engine;
    // tremolo_amplitude_init(&a_engine, SAMPLE_RATE);
    // // harmonic_trem_amplitude_engine a_engine;
    // // harmonic_tremolo_amplitude_init(&a_engine, SAMPLE_RATE);
    
    // amp_model a_mod;
    // amp_model_init(&a_mod, SAMPLE_RATE, FRAMES_PER_BUFFER);
    // amp_head a_head;
    // amp_head_init(&a_head, SAMPLE_RATE, FRAMES_PER_BUFFER);
    // amp_cab a_cab;
    // amp_cab_init(&a_cab, SAMPLE_RATE);
    // master_effects_engine master_engine;
    // master_effects_init(&master_engine, FRAMES_PER_BUFFER);


    // // append the effects modules to the fx_chain
    // int append_ers[MAX_EFFECTS] = {0};
    // append_ers[0] = fx_chain_append(&chain, &c_engine.base, process_compressor);
    // append_ers[1] = fx_chain_append(&chain, &g_engine.base, process_gain);
    // // append_ers[2] = fx_chain_append(&chain, &eq_engine.base, process_EQ);
    // // append_ers[3] = fx_chain_append(&chain, &b_engine.base, process_bitcrush);
    // append_ers[4] = fx_chain_append(&chain, &a_head.base, process_amp_head);
    // // append_ers[5] = fx_chain_append(&chain, &m_engine.base, process_chorus);
    // // append_ers[5] = fx_chain_append(&chain, &m_engine.base, process_flanger);
    // append_ers[5] = fx_chain_append(&chain, &m_engine.base, process_phaser);
    // // append_ers[6] = fx_chain_append(&chain, &r_engine.base, process_series_ap_reverb);
    // append_ers[6] = fx_chain_append(&chain, &r_engine.base, process_freeverb);
    // // append_ers[7] = fx_chain_append(&chain, &dl_engine.base, process_delay);
    // append_ers[7] = fx_chain_append(&chain, &a_engine.base, process_tremolo);
    // // append_ers[7] = fx_chain_append(&chain, &a_engine.base, process_harmonic_tremolo);
    // append_ers[10] = fx_chain_append(&chain, &a_cab.base, process_amp_cab);
    // // append_ers[10] = fx_chain_append(&chain, &a_mod.base, process_amp_model);
    // append_ers[11] = fx_chain_append(&chain, &master_engine.base, process_master_volume);

    // control registration
    int sig_chain_count = fx_chain_get_count(&chain);
    
    for (int i = 0; i < sig_chain_count; i++) {

        effects_engine* engine = fx_chain_get_module(&chain, i)->engine;
        if (engine->num_controls > 0) {
            // for now we discard the results for register controls, later we should probably log this
            register_controls(engine);
        }
    }
    
    
    void* chain_ptr = &chain;

    // for (int i = 0; i < MAX_EFFECTS; i++) {
       
    //     if (append_ers[i] == 1) {
    //         fprintf(stderr, "Error building fx_chain, at index: %d\n", i);
    //     }
    // }
   
    //Set global caching parameters
    int ctrl_count = get_control_count();                  // Once controls are registered, the shared Params will have been intialized with their default values
    for (int i = 0; i < ctrl_count; i++) {                 // so we set the current values from those 

        //current_params[i] = get_control(i);
        smoother_init(&current_params[i], get_control(i), SMTHER_ATCK_MS, SAMPLE_RATE / FRAMES_PER_BUFFER);
    }

    // Next we initialize the listener thread. This thread listens for control signals from the UI components
    // and update global effects parameters with atomic writes
    if (start_control_listener() != 0) {
        fprintf(stderr, "Could not start the control listener (port 9001 in use?)\n");
        return 1;
    }

    if (start_scope_sender(SAMPLE_RATE) != 0) {
        fprintf(stderr, "Could not start the scope sender\n");
    }

    if (start_metrics_reporter(&metrics) != 0) {
        fprintf(stderr, "Could not start telemetry thread\n");
    }

    // used for telemetry, allong with metrics.c
    QueryPerformanceFrequency(&freq);

    PaStream *stream;
    // fprintf(stderr, "m2_in=%d m2_out=%d in_params.device=%d out_params.device=%d\n",
    //     m2_in, m2_out, in_params.device, out_params.device);
    err = Pa_OpenStream(&stream, &in_params, &out_params, SAMPLE_RATE, FRAMES_PER_BUFFER, paClipOff, callback, chain_ptr);

    if (err != paNoError) {
        fprintf(stderr, "Pa_OpenStream failed: %s\n", Pa_GetErrorText(err));
        Pa_Terminate();
        return 1;
    }

    Pa_StartStream(stream);

    const PaStreamInfo *stream_info = Pa_GetStreamInfo(stream);
    printf("Using ASIO. Actual input latency: %.4f s, output latency: %.4f s\n", stream_info->inputLatency, stream_info->outputLatency);
    printf("Passing audio straight through. Press Enter to stop.\n");
    getchar();

    // stop UI listener thread
    stop_control_listener();

    // stop the analysis tools
    stop_scope_sender();

    // stop Telemetry
    stop_metrics_reporter();

    // free the effects chain
    fx_chain_free(&chain);

    Pa_StopStream(stream);
    Pa_CloseStream(stream);
    Pa_Terminate();
    
    return 0;
}


float passthrough(float signal) {

    return signal;
}

void passthrough_buffer(int buf_size, float* in_buf, float* out_buf) {

    int i = 0;
    float mono_output;

    while (i < buf_size) {

        mono_output = in_buf[i];
        *out_buf++ = mono_output;
        *out_buf++ = mono_output;
        i++;
    }
}


/*
Dead simple distortion effect. Takes a drive value, and a sample. 
Then it adds gain, and clips it without elegance
*/
float basic_clipping(float drive, float signal) {

    float clipped = signal;
    clipped *= drive;

    if (clipped < -1) return -1;
    if (clipped > 1) return 1;

    //if drive is <= 1, then there is nothing to clip
    return signal;
}

float simple_soft_clipping(float drive, float signal) {

    float driven = signal * drive;

    return tanhf(driven);
}

static int list_detected_audio_devices() {

    int num_devices = Pa_GetDeviceCount();
    if (num_devices < 0) {
        fprintf(stderr, "Pa_GetDeviceCount failed: %s\n", Pa_GetErrorText(num_devices));
        Pa_Terminate();
        return 1;
    }

    if (num_devices == 0) {
        printf("No audio devices found.\n");
    } else {
        printf("Found %d audio device(s):\n\n", num_devices);
        for (PaDeviceIndex i = 0; i < num_devices; i++) {
            const PaDeviceInfo *info = Pa_GetDeviceInfo(i);
            if (info != NULL) {
                print_device_info(i, info);
            } else {
                printf("Device #%d: (could not retrieve info)\n\n", i);
            }
        }
    }

    Pa_Terminate();
    return 0;
}

static void print_device_info(PaDeviceIndex index, const PaDeviceInfo *info) {
    const PaHostApiInfo *host_api_info = Pa_GetHostApiInfo(info->hostApi);
    PaDeviceIndex default_input = Pa_GetDefaultInputDevice();
    PaDeviceIndex default_output = Pa_GetDefaultOutputDevice();

    printf("Device #%d: %s\n", index, info->name);
    printf("  Host API:             %s\n", host_api_info ? host_api_info->name : "Unknown");
    printf("  Max input channels:   %d\n", info->maxInputChannels);
    printf("  Max output channels:  %d\n", info->maxOutputChannels);
    printf("  Default sample rate:  %.0f Hz\n", info->defaultSampleRate);
    printf("  Default low latency:  in=%.4fs  out=%.4fs\n",
           info->defaultLowInputLatency, info->defaultLowOutputLatency);
    printf("  Default high latency: in=%.4fs  out=%.4fs\n",
           info->defaultHighInputLatency, info->defaultHighOutputLatency);

    if (index == default_input) {
        printf("  --> This is the default INPUT device\n");
    }
    if (index == default_output) {
        printf("  --> This is the default OUTPUT device\n");
    }

    printf("\n");
}
