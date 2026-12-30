#ifndef SEED_ALLOC_H
#define SEED_ALLOC_H

#include <stddef.h>		// size_t, NULL
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define		NUM_FREE_BUCKETS	10								// the number of memory sizes in the list of freed memory areas
#define		SMALLEST_P2			10								// the smallest memory block allocated is 1024B (2^10)
#define		SMALLEST_BLOCK		((size_t)1 << SMALLEST_P2)					// 1024 B
#define		LARGEST_BLOCK		(SMALLEST_BLOCK << (NUM_FREE_BUCKETS - 1))	// 512 KB

// From libDaisy's linker script: SDRAM (RWX) : ORIGIN = 0xc0000000, LENGTH = 64M
#define SDRAM_BASE	0xC0000000u
#define SDRAM_SIZE	(64u * 1024u * 1024u)
#define SDRAM_END	(SDRAM_BASE + SDRAM_SIZE)					// one past the last byte: 0xC4000000

extern char _esdram_bss[];   									// an address from the linker script; there's no storage behind it

typedef enum {
	SRAM,														// fast: newlib's heap (RAM_D2 under BOOT_SRAM)
	SDRAM														// big: the power-of-two blocks in SDRAM
} ALLOC_TYPE;

// A block that's on a free list. While it's free, its first bytes hold the link to the next
// free block of the same size; once it's handed out, the caller's data overwrites the link.
typedef struct free_block {

	struct free_block* next;					// NULL = last block on this list

} free_block;

typedef struct {

	free_block* free_lists[NUM_FREE_BUCKETS]; 	// one list head per bucket; NULL = list empty
	char* start_SD_heap;						// start address of the SDRAM heap (32-byte aligned)
	char* end_SD_heap;							// end address of the SDRAM heap (one past the last byte)
	char* next_free;							// address of the next never-used memory in the SDRAM heap

} mem_bank;

// Rules for everything below:
//  - every allocation comes back zeroed, or NULL if it can't be met
//  - call these from the main loop only, never from the audio callback
//  - free a block with the same size you allocated it with

// Sets up a bank over [region_start, region_end). Returns 0, or -1 if the region can't hold
// even one block once its start is aligned to 32 bytes.
int mem_bank_init(mem_bank* mbank, char* region_start, char* region_end);

// Forgets every block, free or in use, as if the bank had just been initialised. Only safe
// when nothing allocated from the bank is still in use (e.g. between tests).
void mem_bank_free(mem_bank* mbank);

// a wrapper to handle dispatch between sram allocation and sdram allocation
void* seed_alloc(mem_bank* mbank, ALLOC_TYPE type, size_t size);
void* sram_alloc(size_t size);
void* sdram_alloc(mem_bank* mbank, size_t size);

// a wrapper to handle dispatch between calling plain old free on the obj, or sdram_free.
// It tells them apart by address: anything inside the bank's region goes back to the bank.
void seed_free(mem_bank* mbank, void* obj, size_t size);
void sdram_free(mem_bank* mbank, void* obj, size_t size);


#ifdef __cplusplus
}
#endif
#endif
