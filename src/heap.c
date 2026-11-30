#include "internal.h"
#include "my_alloc.h"


/* The heap itself. The union gives the byte array the alignment of
 * max_align_t without adding any bytes; `alignment` is never accessed. */
static union {
    max_align_t alignment;
    unsigned char bytes[HEAP_SIZE];
} heap_storage;


unsigned char *heap_base(void) {
    return heap_storage.bytes;
}

unsigned char *heap_end(void) {
    return heap_storage.bytes + HEAP_SIZE;
}

void heap_init(void) {

    block_t *first = (block_t *)heap_base();

    first->size     = HEAP_SIZE - HEADER_SIZE;
    first->next     = NULL;
    first->magic    = BLOCK_MAGIC;
    first->is_free  = true;

}
