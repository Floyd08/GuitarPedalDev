// plat_alloc for anything with an ordinary C library heap: the desktop, and the Renode
// firmware (where newlib's calloc gets its memory from our _sbrk). Both kinds of memory come
// from the same heap, because there's only one.

#include <stdlib.h>
#include "plat_alloc.h"

int plat_alloc_init(void) {

	return 0;					// nothing to set up
}

void* plat_alloc(plat_mem_kind kind, size_t size) {

	(void)kind;					// one heap for both kinds
	if (size == 0) {
		return NULL;			// the same rule as the Seed, so code behaves alike everywhere
	}
	return calloc(1, size);		// zeroed
}

void plat_free(void* p, size_t size) {

	(void)size;					// free() keeps its own record of the size
	free(p);					// free(NULL) does nothing
}
