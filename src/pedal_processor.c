#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>
// #include <windows.h>
#include "platform.h"
#include <portaudio.h>
// #include <pa_asio.h>
#include "pedal_processor.h"
#include "fx_chain.h"
#include "control_def.h"
#include "ui_listener.h"
#include "scope_tap.h"
#include "dsp_tools.h"
#include "test_signals.h"
#include "metrics.h"
#include "metrics_reporter.h"

// #define UPDATE_INTERVAL         6                   // The number of controls that are checked and possibly updated per callback cycle

static PaHostApiTypeId get_host_api(void);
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

static int callback(const void *input, void *output, unsigned long frame_count, const PaStreamCallbackTimeInfo *time_info, PaStreamCallbackFlags status_flags, void *user_data) {
    
    (void) frame_count; (void) time_info;

    uint64_t start_us = plat_now_us();
    fx_chain* chain = (fx_chain*)user_data;

    if (effect_requests_pending()) {
        for (int i = 0; i < get_effect_count(); i++) {

            int want = take_effect_request(i);          // -1 = nothing asked, 0 = off, 1 = on
            if (want == 1 && add_fx(get_effect_name(i)) == 0) {
                set_effect_active(i, 1);
            }   
            if (want == 0 && remove_fx(get_effect_name(i)) == 0) {
                set_effect_active(i, 0);
            }
        }
        rebuild_fxchain(chain);
    }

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
    float* out = (float*)output;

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

    // if (print_counter++ % 200 == 0) {
    //     fprintf(stderr, "callback took %.3f ms (worst so far: %.3f ms, budget: %.3f ms)\n",
    //             ms, worst_ms, budget_ms);
    // }
    uint32_t clbk_us, underflows = 0, overflows = 0;

    clbk_us = (uint32_t)(plat_now_us() - start_us);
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

    PaHostApiTypeId platformAPI = get_host_api();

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
        
        m2_in = find_device_by_name_and_api(argv[1], 1, platformAPI);
        m2_out = find_device_by_name_and_api(argv[1], 0, platformAPI);
    }
    else {

        m2_in = find_device_by_name_and_api(argv[1], 1, platformAPI);
        m2_out = find_device_by_name_and_api(argv[2], 0, platformAPI);
    }

    if (m2_in == paNoDevice || m2_out == paNoDevice) {
        // fprintf(stderr, "Could not find M2 under ASIO host API.\n");
        fprintf(stderr, "Could not find specified Audio Device.\n");
        Pa_Terminate();
        return 1;
    }


    PaStreamParameters in_params = {
        .device = m2_in,
        .channelCount = NUM_IN_CHANNELS,
        .sampleFormat = paFloat32,
        .suggestedLatency = (double)FRAMES_PER_BUFFER / SAMPLE_RATE,
    };
    PaStreamParameters out_params = {
        .device = m2_out,
        .channelCount = NUM_OUT_CHANNELS,
        .sampleFormat = paFloat32,
        .suggestedLatency = (double)FRAMES_PER_BUFFER / SAMPLE_RATE,
    };

    //Initialize effects
    fx_chain chain;
    int chain_err = fx_chain_init(&chain, SAMPLE_RATE, FRAMES_PER_BUFFER);                  // Charlotte Bronte joke here
    if(chain_err != 0) {

        fprintf(stderr, "fx_chain init failed \n");
        
        Pa_Terminate();
        return 1;
    }

    for(int i = 0; i < CHAIN_SLOTS; i++) {

        effects_engine* engine = get_fx_pointer(i);

        if (register_controls(engine) != 0) {

            fprintf(stderr, "Could not register %s: it won't appear in the control panel\n", ordered_effects[i]);
        }
        else if (strcmp(engine->name, ordered_effects[i]) != 0) {

            fprintf(stderr, "Engine name \"%s\" doesn't match \"%s\": the panel can't switch it\n", engine->name, ordered_effects[i]);
        }
    }

    int build_err;
    build_err = build_dflt_signal_config(&chain);
    if (build_err != 0) {
        fprintf(stderr, "Effects chain initialization failed\n");

        fx_chain_free(&chain);
        Pa_Terminate();
        return 1;
    }
    // switch on the controls
    for(int i = 0; i < dflt_num_effects; i++) {

        set_effect_active(find_effect(dflt_signal_config[i]), 1);
    }

    void* chain_ptr = &chain;

   
    //Set global caching parameters
    int ctrl_count = get_control_count();                  // Once controls are registered, the shared Params will have been intialized with their default values
    for (int i = 0; i < ctrl_count; i++) {                 // so we set the current values from those, and set the display value for the first time

        //current_params[i] = get_control(i);
        smoother_init(&current_params[i], get_control(i), SMTHER_ATCK_MS, SAMPLE_RATE / FRAMES_PER_BUFFER);
        set_display_value(i, get_control_func(i)(e_points[i], get_control(i)));
    }

    // Next we initialize the listener thread. This thread listens for control signals from the UI components
    // and update global effects parameters with atomic writes
    if (start_control_listener() != 0) {
        fprintf(stderr, "Could not start the control listener (port 9001 in use?)\n");

        fx_chain_free(&chain);
        Pa_Terminate();
        return 1;
    }

    if (start_scope_sender(SAMPLE_RATE) != 0) {
        fprintf(stderr, "Could not start the scope sender\n");
    }

    if (start_metrics_reporter(&metrics) != 0) {
        fprintf(stderr, "Could not start telemetry thread\n");
    }

    PaStream *stream;
    // fprintf(stderr, "m2_in=%d m2_out=%d in_params.device=%d out_params.device=%d\n",
    //     m2_in, m2_out, in_params.device, out_params.device);
    err = Pa_OpenStream(&stream, &in_params, &out_params, SAMPLE_RATE, FRAMES_PER_BUFFER, paClipOff, callback, chain_ptr);

    if (err != paNoError) {

        fprintf(stderr, "Pa_OpenStream failed: %s\n", Pa_GetErrorText(err));

        stop_scope_sender();
        stop_metrics_reporter();
        stop_control_listener();

        fx_chain_free(&chain);
        Pa_Terminate();
        return 1;
    }

    Pa_StartStream(stream);

    const PaStreamInfo *stream_info = Pa_GetStreamInfo(stream);
    const PaHostApiInfo* api_info = Pa_GetHostApiInfo(Pa_GetDeviceInfo(m2_in)->hostApi);

    printf("Using %s. Actual input latency: %.4f s, output latency: %.4f s\n", api_info->name, stream_info->inputLatency, stream_info->outputLatency);
    printf("Passing audio straight through. Press Enter to stop.\n");
    getchar();

    // stop the analysis tools
    stop_scope_sender();

    // stop Telemetry
    stop_metrics_reporter();

    // Stop the Audio stream
    Pa_StopStream(stream);
    Pa_CloseStream(stream);

    // stop UI listener thread
    stop_control_listener();

    // free the effects chain
    fx_chain_free(&chain);
    Pa_Terminate();
    
    return 0;
}

static PaHostApiTypeId get_host_api(void) {

    #if defined(_WIN32)
        return paASIO;

    #elif defined(__APPLE__)
        return paCoreAudio;

    #elif defined(__linux__)
        if (Pa_HostApiTypeIdToHostApiIndex(paJACK) < 0) {
            return paALSA;
        }
        return paJACK;
    
    #else
        #error "No audio host API chosen for this operating system"

    #endif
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
