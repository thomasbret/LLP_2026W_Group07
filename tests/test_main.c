/* Allocator tests: allocation, splitting, freeing, coalescing, invalid
 * requests, exhaustion, layout.
 *
 * Every test starts from heap_init(), and heap_check() runs after every
 * allocator operation (via INIT() and ALLOC()). Expected sizes and offsets
 * are computed from HEADER_SIZE / ALIGNMENT / HEAP_SIZE, never hardcoded,
 * so the tests pass for any HEAP_SIZE >= 4 KiB and any platform alignment.
 *
 * Run:  make test   |   make HEAP_SIZE=4096 test   |   make debug
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "internal.h"
#include "my_alloc.h"

_Static_assert(HEAP_SIZE >= 4096, "tests assume a heap of at least 4 KiB");

/* ---------------------------------------------------------------- harness */

static int checks;
static int failures;

static bool check_at(bool ok, const char *expr, const char *file, int line) {
    checks++;
    if (!ok) {
        failures++;
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", file, line, expr);
    }
    return ok;
}

#define CHECK(cond) check_at((cond), #cond, __FILE__, __LINE__)

/* Allocator calls that run heap_check() right after the operation. */
#define INIT()   init_checked(__FILE__, __LINE__)
#define ALLOC(n) alloc_checked((n), __FILE__, __LINE__)
#define FREE(p)  free_checked((p), __FILE__, __LINE__)

static void init_checked(const char *file, int line) {
    heap_init();
    check_at(heap_check() == 0, "heap_check() == 0 after heap_init()", file, line);
}

static void *alloc_checked(size_t size, const char *file, int line) {
    void *p = my_alloc(size);
    check_at(heap_check() == 0, "heap_check() == 0 after my_alloc()", file, line);
    return p;
}

static my_free_status free_checked(void *ptr, const char *file, int line) {
    my_free_status st = my_free(ptr);
    check_at(heap_check() == 0, "heap_check() == 0 after my_free()", file, line);
    return st;
}

/* ---------------------------------------------------------------- helpers */

#define TOTAL_PAYLOAD ((size_t)HEAP_SIZE - HEADER_SIZE)   /* free bytes after heap_init */

/* Offset of p from the heap start. Goes through uintptr_t on purpose: if the
 * allocator is buggy, p may point outside the heap, and subtracting pointers
 * into different objects would be undefined behaviour. An out-of-heap p
 * gives a huge (wrapped) or >= HEAP_SIZE value, which the callers reject. */
static size_t heap_offset(const void *p) {
    return (size_t)((uintptr_t)p - (uintptr_t)heap_base());
}

/* p is a plausible payload pointer for a request of `size` bytes: inside the
 * heap, after at least one header, aligned, and the payload fits. Alignment
 * is checked on the offset, which is portable because the heap start itself
 * is aligned to max_align_t. */
static bool payload_ok(const void *p, size_t size) {
    if (p == NULL) {
        return false;
    }
    size_t off = heap_offset(p);
    return off >= HEADER_SIZE && off <= HEAP_SIZE
        && off % ALIGNMENT == 0
        && size <= HEAP_SIZE - off;
}

/* Only for pointers that passed payload_ok(). */
static const block_t *header_of(const void *p) {
    return (const block_t *)((const unsigned char *)p - HEADER_SIZE);
}

static const block_t *first_block(void) {
    return (const block_t *)heap_base();
}

/* Upper bound on the number of blocks; guards walks against cycles. */
//#define MAX_BLOCKS ((size_t)HEAP_SIZE / (HEADER_SIZE + MIN_PAYLOAD))

/* The following walk the chain via next. They are only meaningful after
 * heap_check() has passed, which every test verifies first. */

static size_t count_blocks(void) {
    size_t n = 0;
    for (const block_t *b = first_block(); b != NULL && n <= MAX_BLOCKS; b = b->next) {
        n++;
    }
    return n;
}

static const block_t *block_at(size_t index) {
    const block_t *b = first_block();
    for (size_t i = 0; i < index && b != NULL; i++) {
        b = b->next;
    }
    return b;
}

static size_t count_free_blocks(void) {
    size_t n = 0, steps = 0;
    for (const block_t *b = first_block(); b != NULL && steps <= MAX_BLOCKS; b = b->next, steps++) {
        n += b->is_free;
    }
    return n;
}

/* First block starts at heap[0]; every block ends inside the heap; the last
 * one ends exactly at heap + HEAP_SIZE. Walks by computed offsets and checks
 * bounds before reading each header, so it is safe even on a broken heap. */
static void check_layout(const char *file, int line) {
    size_t offset = 0;
    size_t steps = 0;
    bool ok = true;

    check_at(first_block() == (const block_t *)heap_base(),
             "first block starts at heap[0]", file, line);

    while (ok && steps++ <= MAX_BLOCKS) {
        ok = check_at(HEAP_SIZE - offset >= HEADER_SIZE,
                      "header fits inside the heap", file, line);
        if (!ok) break;

        const block_t *b = (const block_t *)(heap_base() + offset);
        ok = check_at(b->size <= HEAP_SIZE - offset - HEADER_SIZE,
                      "block does not extend past the heap end", file, line);
        if (!ok) break;

        size_t end = offset + HEADER_SIZE + b->size;
        if (b->next == NULL) {
            check_at(end == HEAP_SIZE, "last block ends exactly at the heap end", file, line);
            return;
        }
        ok = check_at(end < HEAP_SIZE, "non-last block ends before the heap end", file, line);
        offset = end;
    }
    if (ok) {   /* ran out of steps without reaching next == NULL */
        check_at(false, "block chain terminates", file, line);
    }
}

#define CHECK_LAYOUT() check_layout(__FILE__, __LINE__)

/* Snapshot of all heap bytes, to prove a failed request changes nothing. */
static unsigned char snapshot[HEAP_SIZE];

static void take_snapshot(void) {
    memcpy(snapshot, heap_base(), HEAP_SIZE);
}

static bool heap_unchanged(void) {
    return memcmp(snapshot, heap_base(), HEAP_SIZE) == 0;
}

/* ------------------------------------------------------------------ tests */

static void test_init(void) {
    INIT();
    CHECK(count_blocks() == 1);
    CHECK(first_block()->is_free);
    CHECK(first_block()->size == TOTAL_PAYLOAD);
    CHECK_LAYOUT();
}

static void test_init_resets(void) {
    INIT();
    CHECK(ALLOC(ALIGNMENT) != NULL);
    CHECK(ALLOC(ALIGNMENT) != NULL);
    INIT();
    CHECK(count_blocks() == 1);
    CHECK(first_block()->is_free);
    CHECK(first_block()->size == TOTAL_PAYLOAD);
}

static void test_one_alloc(void) {
    INIT();
    unsigned char *p = ALLOC(1);
    if (!CHECK(payload_ok(p, 1))) return;

    CHECK(heap_offset(p) == HEADER_SIZE);          /* first fit: first block */
    const block_t *b = header_of(p);
    CHECK(!b->is_free);
    CHECK(b->magic == BLOCK_MAGIC);
    CHECK(b->size == ALIGN_UP((size_t)1));         /* rounded up to ALIGNMENT */

    p[0] = 0xAB;                                   /* payload is writable */
    CHECK(heap_check() == 0);
    CHECK_LAYOUT();
}

static void test_rounding(void) {
    const size_t sizes[] = { 1, ALIGNMENT - 1, ALIGNMENT, ALIGNMENT + 1, 3 * ALIGNMENT - 1 };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        INIT();
        void *p = ALLOC(sizes[i]);
        if (!CHECK(payload_ok(p, sizes[i]))) continue;
        CHECK(header_of(p)->size == ALIGN_UP(sizes[i]));
    }
}

static void test_many_allocs(void) {
    const size_t sizes[] = { 1, ALIGNMENT - 1, ALIGNMENT, ALIGNMENT + 1, 100, 1000, 4 * ALIGNMENT };
    enum { N = sizeof sizes / sizeof sizes[0] };
    unsigned char *p[N];

    INIT();
    for (size_t i = 0; i < N; i++) {
        p[i] = ALLOC(sizes[i]);
        if (!CHECK(payload_ok(p[i], sizes[i]))) return;
        memset(p[i], (int)(i + 1), sizes[i]);
    }

    /* First fit on a fresh heap places the blocks back to back. */
    CHECK(heap_offset(p[0]) == HEADER_SIZE);
    for (size_t i = 1; i < N; i++) {
        CHECK(heap_offset(p[i]) == heap_offset(p[i - 1]) + ALIGN_UP(sizes[i - 1]) + HEADER_SIZE);
    }

    /* Distinct, and no allocation overwrote another one's bytes. */
    for (size_t i = 0; i < N; i++) {
        for (size_t j = i + 1; j < N; j++) {
            CHECK(p[i] != p[j]);
        }
        bool intact = true;
        for (size_t k = 0; k < sizes[i]; k++) {
            intact = intact && p[i][k] == (unsigned char)(i + 1);
        }
        CHECK(intact);
    }

    CHECK(count_blocks() == N + 1);                /* N used + 1 free rest */
    CHECK(block_at(N) != NULL && block_at(N)->is_free);
    CHECK(heap_check() == 0);
    CHECK_LAYOUT();
}

static void test_split(void) {
    const size_t n = 3 * ALIGNMENT;

    INIT();
    void *p = ALLOC(n);
    if (!CHECK(payload_ok(p, n))) return;

    CHECK(count_blocks() == 2);
    const block_t *used = block_at(0);
    const block_t *rest = block_at(1);
    if (!CHECK(rest != NULL)) return;

    CHECK(!used->is_free);
    CHECK(used->size == n);
    CHECK(rest->is_free);
    CHECK(rest->magic == BLOCK_MAGIC);
    CHECK(heap_offset(rest) == HEADER_SIZE + n);
    CHECK(rest->size == TOTAL_PAYLOAD - n - HEADER_SIZE);
    CHECK(rest->next == NULL);
    CHECK_LAYOUT();
}

/* Remainder exactly HEADER_SIZE + MIN_PAYLOAD: still worth splitting. */
static void test_split_at_threshold(void) {
    const size_t n = TOTAL_PAYLOAD - (HEADER_SIZE + MIN_PAYLOAD);

    INIT();
    void *p = ALLOC(n);
    if (!CHECK(payload_ok(p, n))) return;

    CHECK(count_blocks() == 2);
    CHECK(block_at(0)->size == n);
    CHECK(block_at(1) != NULL && block_at(1)->is_free && block_at(1)->size == MIN_PAYLOAD);
    CHECK_LAYOUT();
}

/* Remainder one ALIGNMENT below the threshold: hand out the whole block. */
static void test_no_split_below_threshold(void) {
    const size_t n = TOTAL_PAYLOAD - (HEADER_SIZE + MIN_PAYLOAD) + ALIGNMENT;

    INIT();
    void *p = ALLOC(n);
    if (!CHECK(payload_ok(p, n))) return;

    CHECK(count_blocks() == 1);
    CHECK(!first_block()->is_free);
    CHECK(first_block()->size == TOTAL_PAYLOAD);
    CHECK_LAYOUT();
}

static void test_zero_size(void) {
    INIT();
    CHECK(ALLOC(ALIGNMENT) != NULL);               /* non-trivial heap */
    take_snapshot();

    CHECK(ALLOC(0) == NULL);
    CHECK(heap_unchanged());
}

static void test_too_large(void) {
    INIT();
    CHECK(ALLOC(ALIGNMENT) != NULL);
    if (!CHECK(block_at(1) != NULL && block_at(1)->is_free)) return;
    const size_t largest_free = block_at(1)->size;
    take_snapshot();

    /* Rejected before rounding: rounding would overflow size_t. */
    CHECK(ALLOC(SIZE_MAX) == NULL);
    CHECK(heap_unchanged());
    CHECK(ALLOC(SIZE_MAX - (ALIGNMENT - 1) + 1) == NULL);
    CHECK(heap_unchanged());

    /* Largest size that rounds safely, but it cannot fit. */
    CHECK(ALLOC(SIZE_MAX - (ALIGNMENT - 1)) == NULL);
    CHECK(heap_unchanged());

    /* Bigger than any free block. */
    CHECK(ALLOC(HEAP_SIZE) == NULL);
    CHECK(heap_unchanged());
    CHECK(ALLOC(largest_free + 1) == NULL);
    CHECK(heap_unchanged());

    /* Exactly the largest free block still works. */
    void *p = ALLOC(largest_free);
    CHECK(payload_ok(p, largest_free));
    CHECK(count_free_blocks() == 0);
    CHECK_LAYOUT();
}

/* One allocation takes the whole heap; then nothing fits. */
static void test_exhaustion_one_block(void) {
    INIT();
    void *p = ALLOC(TOTAL_PAYLOAD);
    if (!CHECK(payload_ok(p, TOTAL_PAYLOAD))) return;
    CHECK(count_blocks() == 1);
    take_snapshot();

    CHECK(ALLOC(1) == NULL);
    CHECK(heap_unchanged());
    CHECK_LAYOUT();
}

/* Fill the heap with minimum-size blocks until my_alloc fails.
 * Each block uses u = HEADER_SIZE + ALIGNMENT bytes. Splitting continues
 * while the remainder can hold another block, and the last allocation takes
 * the whole remaining free block, so exactly HEAP_SIZE / u allocations
 * succeed and the last payload is ALIGNMENT + HEAP_SIZE % u. */
static void test_exhaustion_small_blocks(void) {
    const size_t u = HEADER_SIZE + ALIGNMENT;
    const size_t expected = HEAP_SIZE / u;
    size_t count = 0;

    INIT();
    while (count <= expected) {
        void *p = ALLOC(ALIGNMENT);
        if (p == NULL) break;
        if (!CHECK(payload_ok(p, ALIGNMENT))) return;
        count++;
    }

    CHECK(count == expected);
    CHECK(count_blocks() == expected);
    CHECK(count_free_blocks() == 0);
    const block_t *last = block_at(expected - 1);
    CHECK(last != NULL && last->next == NULL && last->size == ALIGNMENT + HEAP_SIZE % u);
    CHECK_LAYOUT();

    take_snapshot();
    CHECK(ALLOC(1) == NULL);
    CHECK(heap_unchanged());
}

static void test_first_and_last_block(void) {
    INIT();
    CHECK_LAYOUT();
    void *first = ALLOC(1);
    CHECK_LAYOUT();
    CHECK(ALLOC(200) != NULL);
    CHECK_LAYOUT();
    CHECK(ALLOC(HEAP_SIZE / 4) != NULL);
    CHECK_LAYOUT();

    /* The first payload's header is the block at heap[0]. */
    if (!CHECK(payload_ok(first, 1))) return;
    CHECK(header_of(first) == first_block());
    CHECK(!first_block()->is_free);
}

/* heap_check() must notice a deliberately broken heap. Each case starts from
 * a fresh heap with [USED][USED][FREE rest], breaks exactly one thing and
 * expects the matching heap_check_result code from internal.h. */
static block_t *writable_block(size_t index) {
    return (block_t *)block_at(index);
}

static bool setup_three_blocks(void) {
    INIT();
    return CHECK(ALLOC(ALIGNMENT) != NULL)
        && CHECK(ALLOC(2 * ALIGNMENT) != NULL)
        && CHECK(count_blocks() == 3);
}

static void test_check_detects_corruption(void) {
    /* Bad magic. */
    if (!setup_three_blocks()) return;
    writable_block(1)->magic ^= 1u;
    CHECK(heap_check() == HEAP_CHECK_BAD_MAGIC);

    /* Size not a multiple of ALIGNMENT. */
    if (!setup_three_blocks()) return;
    writable_block(0)->size += 1;
    CHECK(heap_check() == HEAP_CHECK_BAD_SIZE);

    /* Size below MIN_PAYLOAD. */
    if (!setup_three_blocks()) return;
    writable_block(0)->size = 0;
    CHECK(heap_check() == HEAP_CHECK_BAD_SIZE);

    /* Last block claims more payload than the heap has left. */
    if (!setup_three_blocks()) return;
    writable_block(2)->size += ALIGNMENT;
    CHECK(heap_check() == HEAP_CHECK_OVERRUN);

    /* Non-last block's next does not point right after its payload. */
    if (!setup_three_blocks()) return;
    writable_block(0)->next = writable_block(2);
    CHECK(heap_check() == HEAP_CHECK_BAD_LINK);

    /* Last block's next is not NULL. */
    if (!setup_three_blocks()) return;
    writable_block(2)->next = writable_block(0);
    CHECK(heap_check() == HEAP_CHECK_BAD_LINK);

    /* Two neighbouring free blocks (missed coalescing). */
    if (!setup_three_blocks()) return;
    writable_block(1)->is_free = true;
    CHECK(heap_check() == HEAP_CHECK_ADJACENT_FREE);

    /* Space left after the last block is too small for another block:
     * shrink the free rest by one ALIGNMENT and drop its next to keep the
     * link consistent, so only the leftover tail is wrong. */
    if (!setup_three_blocks()) return;
    block_t *rest = writable_block(2);
    rest->size -= ALIGNMENT;
    rest->next = (block_t *)((unsigned char *)rest + HEADER_SIZE + rest->size);
    CHECK(heap_check() == HEAP_CHECK_TRUNCATED);

    /* A clean heap is accepted again after re-initialising. */
    INIT();
}

/*  Week 3 tests */

static void test_free_and_reuse(void) {
    const size_t sa = 2 * ALIGNMENT;
    const size_t sb = 4 * ALIGNMENT;
    const size_t sc = 2 * ALIGNMENT;

    INIT();
    unsigned char *a = ALLOC(sa);
    unsigned char *b = ALLOC(sb);
    unsigned char *c = ALLOC(sc);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb) && payload_ok(c, sc))) return;

    memset(a, 0xAA, sa);
    memset(c, 0xCC, sc);

    /* Free middle block (surrounded by used blocks, so no merge). */
    CHECK(FREE(b) == MY_FREE_OK);
    CHECK(count_blocks() == 4);
    CHECK(block_at(1) != NULL && block_at(1)->is_free && block_at(1)->size == sb);

    /* First-fit reuses the exact freed slot without disturbing neighbours. */
    unsigned char *b2 = ALLOC(sb);
    if (!CHECK(payload_ok(b2, sb))) return;
    CHECK(b2 == b);
    CHECK(!header_of(b2)->is_free && header_of(b2)->size == sb);
    memset(b2, 0xBB, sb);

    bool intact = true;
    for (size_t i = 0; i < sa; i++) intact = intact && a[i] == 0xAA;
    for (size_t i = 0; i < sc; i++) intact = intact && c[i] == 0xCC;
    CHECK(intact);
    CHECK_LAYOUT();

    /* Reusing a larger freed block with a smaller request splits it again. */
    const size_t big = HEADER_SIZE + 3 * ALIGNMENT;
    INIT();
    void *x = ALLOC(ALIGNMENT);
    void *y = ALLOC(big);
    void *z = ALLOC(ALIGNMENT);
    if (!CHECK(payload_ok(x, ALIGNMENT) && payload_ok(y, big) && payload_ok(z, ALIGNMENT))) return;

    CHECK(FREE(y) == MY_FREE_OK);
    void *y1 = ALLOC(ALIGNMENT);
    if (!CHECK(payload_ok(y1, ALIGNMENT))) return;
    CHECK(y1 == y);
    CHECK(block_at(1) != NULL && !block_at(1)->is_free && block_at(1)->size == ALIGNMENT);
    CHECK(block_at(2) != NULL && block_at(2)->is_free
          && block_at(2)->size == big - ALIGNMENT - HEADER_SIZE);
    CHECK_LAYOUT();
}

static void test_merge_with_next(void) {
    const size_t sa = 2 * ALIGNMENT;
    const size_t sb = 3 * ALIGNMENT;
    const size_t sc = 2 * ALIGNMENT;

    INIT();
    void *a = ALLOC(sa);
    void *b = ALLOC(sb);
    void *c = ALLOC(sc);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb) && payload_ok(c, sc))) return;
    CHECK(count_blocks() == 4);

    /* Free b first, then a -> a (first block) merges forward with b. */
    CHECK(FREE(b) == MY_FREE_OK);
    CHECK(count_blocks() == 4);

    CHECK(FREE(a) == MY_FREE_OK);
    CHECK(count_blocks() == 3);
    CHECK(block_at(0) != NULL && block_at(0)->is_free);
    CHECK(block_at(0)->size == sa + HEADER_SIZE + sb);
    CHECK(block_at(1) == header_of(c) && !block_at(1)->is_free);
    CHECK_LAYOUT();
}

static void test_merge_with_prev(void) {
    const size_t sa = 2 * ALIGNMENT;
    const size_t sb = 3 * ALIGNMENT;
    const size_t sc = 2 * ALIGNMENT;

    INIT();
    void *a = ALLOC(sa);
    void *b = ALLOC(sb);
    void *c = ALLOC(sc);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb) && payload_ok(c, sc))) return;
    CHECK(count_blocks() == 4);

    /* Free a first, then b -> b merges backward into a. */
    CHECK(FREE(a) == MY_FREE_OK);
    CHECK(count_blocks() == 4);

    CHECK(FREE(b) == MY_FREE_OK);
    CHECK(count_blocks() == 3);
    CHECK(block_at(0) != NULL && block_at(0)->is_free);
    CHECK(block_at(0)->size == sa + HEADER_SIZE + sb);
    CHECK(block_at(1) == header_of(c) && !block_at(1)->is_free);
    CHECK_LAYOUT();
}

static void test_merge_with_both(void) {
    const size_t sa = 2 * ALIGNMENT;
    const size_t sb = 3 * ALIGNMENT;
    const size_t sc = 4 * ALIGNMENT;
    const size_t sd = 2 * ALIGNMENT;

    INIT();
    void *a = ALLOC(sa);
    void *b = ALLOC(sb);
    void *c = ALLOC(sc);
    void *d = ALLOC(sd);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb)
               && payload_ok(c, sc) && payload_ok(d, sd))) return;
    CHECK(count_blocks() == 5);

    /* Free a and c, leaving b boxed between two free blocks. */
    CHECK(FREE(a) == MY_FREE_OK);
    CHECK(FREE(c) == MY_FREE_OK);
    CHECK(count_blocks() == 5);

    /* Free b -> merges with both a (prev) and c (next). */
    CHECK(FREE(b) == MY_FREE_OK);
    CHECK(count_blocks() == 3);
    CHECK(block_at(0) != NULL && block_at(0)->is_free);
    CHECK(block_at(0)->size == sa + HEADER_SIZE + sb + HEADER_SIZE + sc);
    CHECK(block_at(1) == header_of(d) && !block_at(1)->is_free);
    CHECK_LAYOUT();

    /* Free d -> merges with both the merged prefix and the trailing free rest. */
    CHECK(FREE(d) == MY_FREE_OK);
    CHECK(count_blocks() == 1);
    CHECK(first_block()->is_free && first_block()->size == TOTAL_PAYLOAD);
    CHECK_LAYOUT();
}

static void test_alloc_after_merge(void) {
    const size_t sa = 4 * ALIGNMENT;
    const size_t sb = 4 * ALIGNMENT;
    const size_t merged_size = sa + HEADER_SIZE + sb;

    INIT();
    void *a = ALLOC(sa);
    void *b = ALLOC(sb);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb))) return;

    /* Occupy the entire trailing free space so no other free block exists. */
    const block_t *rest = block_at(2);
    if (!CHECK(rest != NULL && rest->is_free)) return;
    void *tail = ALLOC(rest->size);
    if (!CHECK(payload_ok(tail, rest->size))) return;
    CHECK(count_free_blocks() == 0);

    /* Freeing only a is not enough for merged_size. */
    CHECK(FREE(a) == MY_FREE_OK);
    take_snapshot();
    CHECK(ALLOC(merged_size) == NULL);
    CHECK(heap_unchanged());

    /* Freeing b merges a and b; now merged_size fits. */
    CHECK(FREE(b) == MY_FREE_OK);
    void *p = ALLOC(merged_size);
    if (!CHECK(payload_ok(p, merged_size))) return;
    CHECK(p == a);
    memset(p, 0x5A, merged_size);
    CHECK(heap_check() == 0);
    CHECK_LAYOUT();

    /* Freeing the last block (next == NULL) and p restores a single free block. */
    CHECK(FREE(tail) == MY_FREE_OK);
    CHECK(FREE(p) == MY_FREE_OK);
    CHECK(count_blocks() == 1);
    CHECK(first_block()->is_free && first_block()->size == TOTAL_PAYLOAD);
    CHECK_LAYOUT();
}

static void test_free_errors(void) {
    const size_t sa = 2 * ALIGNMENT;
    const size_t sb = 3 * ALIGNMENT;
    const size_t sc = 2 * ALIGNMENT;

    INIT();
    unsigned char *a = ALLOC(sa);
    unsigned char *b = ALLOC(sb);
    unsigned char *c = ALLOC(sc);
    if (!CHECK(payload_ok(a, sa) && payload_ok(b, sb) && payload_ok(c, sc))) return;

    /* NULL pointer. */
    take_snapshot();
    CHECK(FREE(NULL) == MY_FREE_NULL);
    CHECK(heap_unchanged());

    /* Unrelated pointers (stack variable and buffer outside the heap). */
    int local = 42;
    take_snapshot();
    CHECK(FREE(&local) == MY_FREE_INVALID);
    CHECK(FREE(snapshot) == MY_FREE_INVALID);
    CHECK(heap_unchanged());

    /* Pointers into the middle of a payload or to a header instead of a payload. */
    take_snapshot();
    CHECK(FREE(a + 1) == MY_FREE_INVALID);
    CHECK(FREE(b + ALIGNMENT) == MY_FREE_INVALID);
    CHECK(FREE(heap_base()) == MY_FREE_INVALID);
    CHECK(FREE(b - HEADER_SIZE) == MY_FREE_INVALID);
    CHECK(heap_unchanged());

    /* Double free of a middle block (a and c are used, so b keeps its header). */
    CHECK(FREE(b) == MY_FREE_OK);
    take_snapshot();
    CHECK(FREE(b) == MY_FREE_DOUBLE);
    CHECK(heap_unchanged());

    /* Double free after a forward merge (a keeps its header at heap[0]). */
    CHECK(FREE(a) == MY_FREE_OK);
    take_snapshot();
    CHECK(FREE(a) == MY_FREE_DOUBLE);
    CHECK(heap_unchanged());

    CHECK_LAYOUT();
}

/* ------------------------------------------------------------------- main */

int main(void) {
    struct { const char *name; void (*fn)(void); } tests[] = {
        { "init",                    test_init },
        { "init resets",             test_init_resets },
        { "one allocation",          test_one_alloc },
        { "rounding",                test_rounding },
        { "many allocations",        test_many_allocs },
        { "split",                   test_split },
        { "split at threshold",      test_split_at_threshold },
        { "no split below threshold", test_no_split_below_threshold },
        { "zero size",               test_zero_size },
        { "too large",               test_too_large },
        { "exhaustion, one block",   test_exhaustion_one_block },
        { "exhaustion, small blocks", test_exhaustion_small_blocks },
        { "first and last block",    test_first_and_last_block },
        { "heap_check detects corruption", test_check_detects_corruption },
        { "free and reuse",          test_free_and_reuse },
        { "merge with next",         test_merge_with_next },
        { "merge with prev",         test_merge_with_prev },
        { "merge with both",         test_merge_with_both },
        { "alloc after merge",       test_alloc_after_merge },
        { "free error cases",        test_free_errors },
    };
    const size_t n = sizeof tests / sizeof tests[0];

    printf("HEAP_SIZE=%zu ALIGNMENT=%zu HEADER_SIZE=%zu\n",
           (size_t)HEAP_SIZE, (size_t)ALIGNMENT, (size_t)HEADER_SIZE);

    for (size_t i = 0; i < n; i++) {
        int before = failures;
        tests[i].fn();
        printf("%-4s %s\n", failures == before ? "ok" : "FAIL", tests[i].name);
    }

    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
