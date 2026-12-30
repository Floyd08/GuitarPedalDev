#ifndef PLAT_ALLOC_H
#define PLAT_ALLOC_H

// Memory for the effects and DSP code. Each platform has its own implementation, chosen by
// the build rather than by #ifdefs:
//   plat_alloc_libc.c   desktop and Renode: calloc and free (CMake builds this one)
//   plat_alloc_seed.c   Daisy Seed: newlib's heap for FAST, power-of-two blocks in SDRAM for BIG
//                       (the Seed's Makefile builds this one)
//
// Rules:
//  - allocations come back zeroed, or NULL if they can't be met
//  - free a block with the same size you asked for when you allocated it
//  - call these from the main loop or the UI thread only, never from the audio callback:
//    allocating takes time, and the Seed's free lists aren't safe to change from two places

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	PLAT_MEM_FAST,		// small, hot data read every sample: filter state, coefficients
	PLAT_MEM_BIG		// large buffers: delay lines, reverb lines, loopers (at most 512 KB each)
} plat_mem_kind;

// Sets the allocator up. Call once at startup, before anything allocates; on the Seed, after
// chip.Init(), which starts the SDRAM. Returns 0, or -1 if the allocator couldn't be set up.
int plat_alloc_init(void);

// Returns size zeroed bytes of the given kind, or NULL (also for size 0).
void* plat_alloc(plat_mem_kind kind, size_t size);

// Gives back a block from plat_alloc, with the size it was allocated with. NULL is ignored.
void plat_free(void* p, size_t size);

#ifdef __cplusplus
}
#endif
#endif
