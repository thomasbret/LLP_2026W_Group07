/* heap_print(): human-readable view of the heap, one line per block.
 *
 * Columns: block index, offset of the block's header, payload size, state.
 * The payload starts HEADER_SIZE bytes after the header.
 *
 * Offsets are relative to the heap start instead of raw addresses, so the
 * output is identical across runs (no ASLR noise) and easy to compare.
 *
 * The walk is defensive because heap_print() is most useful exactly when the
 * heap is broken: it never reads a header that does not fit in the heap,
 * advances by the computed offset instead of trusting the stored next
 * pointer, and stops with a "!!" line at the first inconsistency.
 * (heap_check() is the real verifier; this only avoids crashing.)
 */
#include <stdio.h>

#include "internal.h"
#include "my_alloc.h"

void heap_print(void) {
    const size_t heap_size = HEAP_SIZE;
    unsigned char *base = heap_base();

    size_t offset = 0;              /* offset of the current header, <= heap_size */
    size_t blocks = 0;
    size_t used_bytes = 0;
    size_t free_bytes = 0;
    size_t largest_free = 0;

    printf(" #  header    size  state\n");

    for (;;) {
        if (heap_size - offset < HEADER_SIZE) {
            printf("!! header at offset %zu does not fit in the heap\n", offset);
            break;
        }

        block_t *b = (block_t *)(base + offset);

        if (b->magic != BLOCK_MAGIC) {
            printf("!! bad magic at offset %zu\n", offset);
            break;
        }
        if (b->size % ALIGNMENT != 0) {
            printf("!! block %zu at offset %zu: payload size %zu is not a multiple of %zu\n",
                   blocks, offset, b->size, (size_t)ALIGNMENT);
            break;
        }
        if (b->size > heap_size - offset - HEADER_SIZE) {
            printf("!! block %zu at offset %zu: payload size %zu runs past the heap end\n",
                   blocks, offset, b->size);
            break;
        }

        printf("%2zu %7zu %7zu  %s\n", blocks, offset, b->size, b->is_free ? "FREE" : "USED");

        blocks++;
        if (b->is_free) {
            free_bytes += b->size;
            if (b->size > largest_free) {
                largest_free = b->size;
            }
        } else {
            used_bytes += b->size;
        }

        size_t end = offset + HEADER_SIZE + b->size;   /* <= heap_size, checked above */

        if (end == heap_size) {
            if (b->next != NULL) {
                printf("!! last block %zu has a non-NULL next pointer\n", blocks - 1);
            }
            break;
        }
        /* end is aligned and < heap_size, so base + end is a valid block address
         * and == is a well-defined comparison. */
        if (b->next != (block_t *)(base + end)) {
            printf("!! block %zu: next does not point right after its payload\n", blocks - 1);
            break;
        }
        offset = end;
    }

    printf("-- %zu used and %zu free bytes, largest free block %zu\n",
           used_bytes, free_bytes, largest_free);
}
