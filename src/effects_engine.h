#ifndef FX_ENGINE_H
#define FX_ENGINE_H

#include "control_def.h"

typedef void (*prcs_function)(effects_engine*, float* , float*, int);
typedef void (*free_func)(effects_engine*);

struct effects_engine {

	const char* name;						// this name needs to match the name given in effect_registry.h and fx_chain.h
	const ControlDef* controls;
	int num_controls;
	const char* colour;

	int bypass;
	prcs_function prcs;
	free_func freedom;
};

// A wrapper struct, so effects modules can return their own control defs
typedef struct {

	ControlDef* controls;
	int num_controls;

} control_info;

void effects_engine_init(effects_engine* base, char* name);
//control_info get_control_info(effects_engine* engine);

#endif