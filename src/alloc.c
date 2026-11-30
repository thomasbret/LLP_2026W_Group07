#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "internal.h"
#include "my_alloc.h"


/* Going through the block chain and looking for the first heap that
 * is atleast 'size'-large. If we don't find one we return NULL.*/
static block_t *find_first_fit(size_t rounded) {
    block_t *b = (block_t *)heap_base();

    while (b != NULL) {
        if (b->is_free && b->size >= rounded)
            return b;
        b = b->next;
    }
    return NULL;
}


/* Cutting 'b' into 'rounded' size block and the rest. We make sure
 * that the rest is large enough for this.
 * (the check is below in my_alloc). */
static void split_block(block_t *b, size_t rounded) {
    /* The header for the new block is right after the end of the previous. */
    block_t *rest = (block_t *)((unsigned char *)b + HEADER_SIZE + rounded);

    /* Filling in the new block before updating b to avoid issues and
     * inconsistencies. */
    rest->size    = b->size - rounded - HEADER_SIZE;
    rest->next    = b->next;
    rest->magic   = BLOCK_MAGIC;
    rest->is_free = true;

    b->size = rounded;
    b->next = rest;
}


void *my_alloc(size_t size) {
    /* Validating the heap first before doing any changes. First we check the size. */
    if (size == 0)
        return NULL;

    /* Comes before the rounding so as to avoid overflow for large sizes. */
    if (size > SIZE_MAX - (ALIGNMENT - 1))
        return NULL;

    size_t rounded = ALIGN_UP(size);

    /* Looking for the first fitting block. Returning NULL if none are found. */
    block_t *b = find_first_fit(rounded);
    if (b == NULL)
        return NULL;

    /* Splitting the block if the rest is large enough. Otherwise the block stays one. */
    if (b->size - rounded >= HEADER_SIZE + MIN_PAYLOAD)
        split_block(b, rounded);

    /* Updating the block to used, and returning the pointer to the payload. */
    b->is_free = false;
    return block_payload(b);
}
