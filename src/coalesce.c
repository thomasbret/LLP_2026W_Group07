/*
 * coalesce.c — merging free neighbours (Person B)
 *
 * TEMPORARY PLACEHOLDER so the project builds and my_free() can be tested.
 * Person B replaces the body of coalesce() with the real merging code.
 * Until then, heap_check() will report HEAP_CHECK_ADJACENT_FREE after some
 * frees — that is expected.
 */
#include "internal.h"

void coalesce(block_t *b)
{
    (void)b;   /* TODO (Person B): merge with next, then with previous */
}
