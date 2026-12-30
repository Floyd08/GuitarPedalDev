// plat_alloc for the Daisy Seed: FAST comes from newlib's heap (RAM_D2 under BOOT_SRAM), BIG
// from the power-of-two blocks in SDRAM that seed_alloc manages.

#include <stdint.h>
#include "plat_alloc.h"
#include "seed_alloc.h"

static mem_bank bank;			// the Seed's one SDRAM bank: everything after the test arrays
static int ready = 0;			// set by plat_alloc_init(); until then BIG requests fail

int plat_alloc_init(void) {

	// _esdram_bss is the end of .sdram_bss (the TEST_BUFFER arrays live there); the bank
	// takes the rest of SDRAM
	if (mem_bank_init(&bank, _esdram_bss, (char*)(uintptr_t)SDRAM_END) != 0) {
		return -1;
	}
	ready = 1;
	return 0;
}

void* plat_alloc(plat_mem_kind kind, size_t size) {

	switch (kind) {
		case PLAT_MEM_FAST:
			return seed_alloc(&bank, SRAM, size);
		case PLAT_MEM_BIG:
			if (!ready) {
				return NULL;	// SDRAM may not be running yet: refuse rather than fault
			}
			return seed_alloc(&bank, SDRAM, size);
	}
	return NULL;
}

void plat_free(void* p, size_t size) {

	seed_free(&bank, p, size);	// SDRAM or newlib's heap, told apart by the address
}
