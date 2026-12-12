/*
 * coalesce.c — merging free neighbours (Person B)
 */
#include "internal.h"

static void merge(block_t *b1, block_t *b2) {
    b1->size += HEADER_SIZE + b2->size;
    b1->next = b2->next;
    b2->magic = 0;
}

static block_t *find_prev_block(block_t *target) {
    block_t *b = (block_t *) heap_base();

    // If this is the first block, return NULL
    if (b == target) {
        return NULL;
    }
    size_t steps = 0;
    while (b != NULL) {
        if (++steps > MAX_BLOCKS + 1) {
            return NULL;
        }

        if (b->next == target) {
            return b;
        }
        b = b->next;
    }

    return NULL;
}

void coalesce(block_t *b)
{   // b points to the block header
    // If b is NULL or it isn't free, return
    if (b == NULL || !b->is_free) {
        return;
    }
    // Edge cases:
    // b is the first block: if it has a free next it merges with it, prev is NULL, skips it
    // b is the last block: b->next is NULL, doesn't merge it with next, only with prev if exists
    // b is the only first and last block (fills out the entire heap): no merge, free.c only sets it to free
    // prev is free and b->next is free: first it merges with next, then with prev 

    // If b has a next block, and it is free, then merge them
    if (b->next != NULL && b->next->is_free) {
        merge(b, b->next);
    }

    // Find previous, if it exists and is free, merge it with b
    block_t *prev = find_prev_block(b);
    if (prev != NULL && prev->is_free) {
        merge(prev, b);
    }

}
