#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "seed_alloc.h"

// The bucket for a request: the smallest power-of-two block, from 1 KB up, that holds `size`
// bytes. Returns -1 for 0 bytes, or for more than the largest block. alloc and free both use
// this, so they always agree on which list a block belongs to.
static int bucket_for(size_t size) {

	if (size == 0) {
		return -1;
	}

	size_t block = SMALLEST_BLOCK;
	for (int k = 0; k < NUM_FREE_BUCKETS; k++) {
		if (size <= block) {
			return k;
		}
		block <<= 1;
	}
	return -1;							// bigger than the largest block
}

// The size in bytes of the blocks in bucket k
static size_t bucket_size(int k) {

	return SMALLEST_BLOCK << k;
}

int mem_bank_init(mem_bank* mbank, char* region_start, char* region_end) {

	uintptr_t aligned_start = (uintptr_t)region_start;
	aligned_start = (aligned_start + 31) & ~(uintptr_t)31;			// round up to the next multiple of 32

	for (int i = 0; i < NUM_FREE_BUCKETS; i++) {
		mbank->free_lists[i] = NULL;
	}

	mbank->start_SD_heap = (char*)aligned_start;
	mbank->end_SD_heap = region_end;
	mbank->next_free = (char*)aligned_start;

	// too small for even one block? (compared as integers, so a start past the end is caught too)
	if (aligned_start + SMALLEST_BLOCK > (uintptr_t)region_end) {
		return -1;
	}
	return 0;
}

void mem_bank_free(mem_bank* mbank) {

	for (int i = 0; i < NUM_FREE_BUCKETS; i++) {
		mbank->free_lists[i] = NULL;
	}
	mbank->next_free = mbank->start_SD_heap;
}

void* seed_alloc(mem_bank* mbank, ALLOC_TYPE type, size_t size) {

	switch (type) {
		case SRAM:	return sram_alloc(size);
		case SDRAM:	return sdram_alloc(mbank, size);
	}
	return NULL;						// not a type we know
}

void* sram_alloc(size_t size) {

	if (size == 0) {
		return NULL;					// same rule as sdram_alloc
	}
	return calloc(1, size);				// calloc zeroes the block for us
}

void* sdram_alloc(mem_bank* mbank, size_t size) {

	int k = bucket_for(size);
	if (k < 0) {
		return NULL;
	}
	size_t block_size = bucket_size(k);

	// a block freed earlier: take it off the front of its list
	free_block* fb = mbank->free_lists[k];
	if (fb != NULL) {
		mbank->free_lists[k] = fb->next;
		memset(fb, 0, block_size);		// after unlinking: this also clears the old link
		return fb;
	}

	// otherwise carve a new block from the never-used memory. The check subtracts rather than
	// adds, so it can't overflow past the end of the address space.
	if ((size_t)(mbank->end_SD_heap - mbank->next_free) < block_size) {
		return NULL;					// out of SDRAM
	}

	char* block = mbank->next_free;
	mbank->next_free += block_size;
	memset(block, 0, block_size);
	
	return block;
}

void seed_free(mem_bank* mbank, void* obj, size_t size) {

	if (obj == NULL) {
		return;							// like free(NULL)
	}

	uintptr_t p = (uintptr_t)obj;
	if (p >= (uintptr_t)mbank->start_SD_heap && p < (uintptr_t)mbank->end_SD_heap) {
		sdram_free(mbank, obj, size);
	}
	else {
		free(obj);
	}
}

void sdram_free(mem_bank* mbank, void* obj, size_t size) {

	if (obj == NULL) {
		return;
	}

	int k = bucket_for(size);
	if (k < 0) {
		return;							// no block of this size was ever handed out
	}

	// push the block onto the front of its list
	free_block* fb = obj;
	fb->next = mbank->free_lists[k];
	mbank->free_lists[k] = fb;
}
