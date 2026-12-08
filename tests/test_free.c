/*
 * test_free.c — Person A's checks for my_free() and pointer validation.
 * Run with:  make test-free
 *
 * These checks do not depend on coalescing, so they pass with the
 * placeholder coalesce() and with Person B's real one.
 */
#include <stdio.h>
#include <string.h>
#include "my_alloc.h"
#include "internal.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

/* Snapshot of the heap, to prove a rejected free changed nothing. */
static unsigned char before[HEAP_SIZE];
static void snap(void)      { memcpy(before, heap_base(), HEAP_SIZE); }
static int  unchanged(void) { return memcmp(before, heap_base(), HEAP_SIZE) == 0; }

int main(void)
{
    heap_init();
    char *a = my_alloc(32);
    char *b = my_alloc(64);
    char *c = my_alloc(16);
    CHECK(a && b && c);

    /* 1. NULL */
    snap();
    CHECK(my_free(NULL) == MY_FREE_NULL);
    CHECK(unchanged());

    /* 2. Unrelated pointer (a stack variable) */
    int local = 0;
    snap();
    CHECK(my_free(&local) == MY_FREE_INVALID);
    CHECK(unchanged());

    /* 3. Pointer into the middle of a payload */
    snap();
    CHECK(my_free(a + 8) == MY_FREE_INVALID);
    CHECK(my_free(b + 1) == MY_FREE_INVALID);
    CHECK(unchanged());

    /* 4. Pointer to a header instead of a payload */
    snap();
    CHECK(my_free(heap_base()) == MY_FREE_INVALID);
    CHECK(unchanged());

    /* 5. Overwritten header: broken magic -> rejected, heap untouched */
    block_t *hc = (block_t *)(c - HEADER_SIZE);
    hc->magic = 0xDEADBEEFu;
    snap();
    CHECK(my_free(c) == MY_FREE_INVALID);
    CHECK(unchanged());
    hc->magic = BLOCK_MAGIC;

    /* 6. Valid free of a middle block (neighbours a and c are used,
     *    so no merge can remove b's header) */
    CHECK(my_free(b) == MY_FREE_OK);
    CHECK(find_payload_block(b) != NULL);

    /* 7. Double free */
    snap();
    CHECK(my_free(b) == MY_FREE_DOUBLE);
    CHECK(unchanged());

    /* 8. Free the first block */
    CHECK(my_free(a) == MY_FREE_OK);

    /* 9. find_payload_block itself */
    CHECK(find_payload_block(NULL) == NULL);
    CHECK(find_payload_block(&local) == NULL);
    CHECK(find_payload_block(c) == (block_t *)(c - HEADER_SIZE));

    if (failures == 0)
        printf("All my_free checks passed.\n");
    else
        printf("%d my_free check(s) failed.\n", failures);
    return failures != 0;
}
