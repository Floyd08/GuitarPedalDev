#include <stdio.h>
#include "effects_engine.h"

void effects_engine_init(effects_engine* base, char* name) {

	base->name = name;
	base->controls = NULL;
	base->num_controls = 0;
	base->colour = NULL;

	base->bypass = OFF;
	base->prcs = NULL;
	base->freedom = NULL;
}
