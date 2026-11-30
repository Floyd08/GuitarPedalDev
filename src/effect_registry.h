#ifndef EFFECT_REGISTRY_H
#define EFFECT_REGISTRY_H

#include <stddef.h>
#include "effects_engine.h"

// engine points at zeroed memory of the entry's size; the initializer treats it as its own engine type.
typedef void (*init_func)(effects_engine*, int sample_rate, int buffer_size);

typedef struct {
	const char* name;			// should match the name given in the initializer
	size_t size;				// saves the size of the effects engine registered
	init_func start_the_func;	// the initializer funktion for the registered effect 
} fx_reg;

// The table itself, and how many entries it has. Defined in effect_registry.c
extern const fx_reg fx_registry[];
extern const int fx_registry_count;

// Returns the entry whose name matches, or NULL if there is none
const fx_reg* fx_registry_find(const char* name);

#endif