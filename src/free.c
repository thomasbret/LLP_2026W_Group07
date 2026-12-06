/*
 * free.c — my_free() and pointer validation (Person A)
 *
 * my_free() never reads a header computed from the caller's pointer.
 * It walks the known block chain from heap[0] and only accepts ptr if it
 * is exactly the payload start of an existing block. A rejected pointer
 * leaves the heap completely unchanged.
 *
 * coalesce() is written by Person B (src/coalesce.c).
 */
#include "internal.h"
#include "my_alloc.h"

/* Upper bound on the number of blocks the heap can hold. Used to stop the
 * walk if a corrupted next link forms a loop. */
#define MAX_BLOCKS (HEAP_SIZE / (HEADER_SIZE + MIN_PAYLOAD))

/*
 * Return the block whose payload starts exactly at ptr, or NULL if none does.
 * Free blocks are returned too, so my_free() can tell a double free apart
 * from an invalid pointer.
 *
 * Only equality (==) is used on ptr: ordering comparisons (<, >) between
 * unrelated pointers are undefined behaviour in C, and equality is enough.
 */
block_t *find_payload_block(const void *ptr)
{
    if (ptr == NULL)
        return NULL;

    size_t steps = 0;
    for (block_t *b = (block_t *)heap_base(); b != NULL; b = b->next) {
        if (++steps > MAX_BLOCKS + 1)
            return NULL;                    /* corrupted chain: give up safely */
        if (block_payload(b) == ptr)
            return b;
    }
    return NULL;
}

my_free_status my_free(void *ptr)
{
    if (ptr == NULL)
        return MY_FREE_NULL;

    block_t *b = find_payload_block(ptr);
    if (b == NULL)
        return MY_FREE_INVALID;             /* not a payload start in the heap */

    if (b->magic != BLOCK_MAGIC)
        return MY_FREE_INVALID;             /* header looks overwritten: don't touch it */

    if (b->is_free)
        return MY_FREE_DOUBLE;

    b->is_free = true;
    coalesce(b);                            /* Person B: merge with free neighbours */
    return MY_FREE_OK;
}
