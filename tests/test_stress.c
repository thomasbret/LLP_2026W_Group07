/*
 * test_stress.c — random alloc/free stress test (Gordan, week 4 checks).
 * Run with:  make test-stress      (also part of  make test  and  make debug)
 *
 * A long random sequence of my_alloc()/my_free() calls is checked against a
 * small reference model: a table of live allocations, each with its pointer,
 * its size and its fill byte. Each step either allocates a random size into
 * a free slot or frees a random live slot.
 *
 *  - every payload is filled with a slot-specific byte and verified before
 *    it is freed, so overlapping allocations are detected
 *  - heap_check() runs after every single operation
 *  - a pointer into the middle of a payload must return MY_FREE_INVALID,
 *    and freed pointers are re-freed now and then to confirm MY_FREE_DOUBLE
 *  - requests go up to HEAP_SIZE/8, so the heap fills up and fragments
 *  - at the end everything is freed and the heap must be one free block of
 *    HEAP_SIZE - HEADER_SIZE bytes again
 *
 * Three profiles run, each with its own seed, so different heap behaviour is
 * covered: "mixed" (requests up to HEAP_SIZE/8, heap fills up and fragments),
 * "small" (tiny requests, many blocks, long chain walks) and "sparse" (frees
 * outnumber allocs, heap mostly empty, merging dominates).
 *
 * A fixed-seed xorshift generator replaces rand() so the sequence is identical
 * on every platform; a failure prints the profile and step so it can be
 * reproduced. Sizes and counts are derived from HEAP_SIZE, so
 * make HEAP_SIZE=4096 test  works too. For a longer run:
 *   make STRESS_STEPS=500000 test-stress      (steps per profile)
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "internal.h"
#include "my_alloc.h"

_Static_assert(HEAP_SIZE >= 4096, "stress test assumes a heap of at least 4 KiB");

/* ---------------------------------------------------------------- harness */

static int checks;
static int failures;
static const char *current_profile = "";
static size_t current_step;

static bool check_at(bool ok, const char *expr, int line) {
    checks++;
    if (!ok) {
        failures++;
        fprintf(stderr, "test_stress.c:%d: CHECK failed in profile %s at step %zu: %s\n",
                line, current_profile, current_step, expr);
    }
    return ok;
}

#define CHECK(cond) check_at((cond), #cond, __LINE__)

/* Allocator calls that run heap_check() right after the operation. */
static void *alloc_checked(size_t size, int line) {
    void *p = my_alloc(size);
    check_at(heap_check() == 0, "heap_check() == 0 after my_alloc()", line);
    return p;
}

static my_free_status free_checked(void *ptr, int line) {
    my_free_status st = my_free(ptr);
    check_at(heap_check() == 0, "heap_check() == 0 after my_free()", line);
    return st;
}

#define ALLOC(n) alloc_checked((n), __LINE__)
#define FREE(p)  free_checked((p), __LINE__)

#define TOTAL_PAYLOAD ((size_t)HEAP_SIZE - HEADER_SIZE)

/* Is p a plausible payload pointer for a request of `size` bytes?
 *
 * off = distance of p from the first heap byte. The subtraction goes through
 * uintptr_t on purpose: subtracting two pointers is only defined in C when
 * both point into the same array, and if the allocator is buggy p may point
 * anywhere (stack, another object). Integer subtraction is always defined;
 * a p below the heap wraps around to a huge off, a p above it gives a large
 * off, and both fail the range check below instead of being undefined. */
static bool payload_ok(const void *p, size_t size) {
    if (p == NULL) return false;
    size_t off = (size_t)((uintptr_t)p - (uintptr_t)heap_base());
    return off >= HEADER_SIZE        /* after at least one header: block 0's
                                        header occupies offsets 0..HEADER_SIZE-1,
                                        so no payload can start before that   */
        && off <= HEAP_SIZE          /* inside the heap, not past its end      */
        && off % ALIGNMENT == 0      /* aligned: the heap array itself is
                                        ALIGNMENT-aligned, so checking the offset
                                        is the same as checking the address    */
        && size <= HEAP_SIZE - off;  /* the payload fits: its last byte,
                                        off + size - 1, is still inside the heap */
}

static const block_t *first_block(void) {
    return (const block_t *)heap_base();
}

/* Only meaningful after heap_check() passed; bounded by MAX_BLOCKS. */
static size_t count_blocks(void) {
    size_t n = 0;
    for (const block_t *b = first_block(); b != NULL && n <= MAX_BLOCKS; b = b->next) n++;
    return n;
}

static bool payload_filled(const unsigned char *p, size_t size, unsigned char fill) {
    for (size_t i = 0; i < size; i++) {
        if (p[i] != fill) return false;
    }
    return true;
}

/* xorshift32: deterministic on every platform, unlike rand(). */
static uint32_t rng_state;

static uint32_t rng_next(void) {
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

/* ------------------------------------------------------------------- test */

enum { SLOTS = 48 };

static struct {
    unsigned char *ptr;
    size_t         size;
    unsigned char  fill;
} live[SLOTS];

/* One stress profile: the knobs run_stress() reads. The three profiles in
 * main() put the heap into different regimes, see the table there. */
typedef struct {
    const char *name;          /* label in the output and in failure messages */
    uint32_t    seed;          /* start value of the random generator; must be
                                  nonzero (xorshift stays at 0 forever). Same
                                  seed -> same alloc/free sequence on every
                                  machine, so failures are reproducible.      */
    size_t      max_request;   /* requests are 1..max_request bytes. Large
                                  requests fill the heap with few blocks, tiny
                                  ones create many blocks and long chains for
                                  my_free() and heap_check() to walk.         */
    int         alloc_of_3;    /* alloc/free ratio: each step draws 0, 1 or 2
                                  and allocates if the draw is below this value,
                                  frees otherwise. 2 -> two allocs per free
                                  (heap fills up), 1 -> two frees per alloc
                                  (heap stays sparse, nearly every free merges).*/
    bool        expect_full;   /* if true, my_alloc() must have returned NULL
                                  at least once, i.e. the heap really ran out of
                                  space; guards against a profile that never
                                  stresses anything. Exhaustion is allowed in
                                  every profile, this only decides whether its
                                  absence is a failure.                        */
} profile_t;

static void run_stress(const profile_t *prof, size_t steps) {
    size_t n_live = 0, n_alloc_ok = 0, n_alloc_null = 0, n_free = 0;
    const size_t max_request = prof->max_request;

    current_profile = prof->name;
    memset(live, 0, sizeof live);
    rng_state = prof->seed;
    heap_init();
    CHECK(heap_check() == 0);

    for (current_step = 0; current_step < steps; current_step++) {
        uint32_t r = rng_next();
        size_t slot = r % SLOTS;
        bool do_alloc = (int)((r >> 8) % 3) < prof->alloc_of_3;

        if (do_alloc) {
            if (live[slot].ptr != NULL) continue;  /* slot busy: try next step */
            size_t size = 1 + (rng_next() % max_request);
            unsigned char *p = ALLOC(size);
            if (p == NULL) {                       /* exhaustion is allowed */
                n_alloc_null++;
                continue;
            }
            if (!CHECK(payload_ok(p, size))) return;
            unsigned char fill = (unsigned char)(0x11 + slot);
            memset(p, fill, size);
            live[slot].ptr = p; live[slot].size = size; live[slot].fill = fill;
            n_live++; n_alloc_ok++;
        } else {
            if (live[slot].ptr == NULL) continue;
            unsigned char *p = live[slot].ptr;
            size_t size = live[slot].size;

            /* Nobody else may have written into this payload. */
            if (!CHECK(payload_filled(p, size, live[slot].fill))) return;

            /* A pointer into the payload (not its start) must be rejected. */
            if (size > 1) {
                CHECK(FREE(p + 1) == MY_FREE_INVALID);
            }
            if (!CHECK(FREE(p) == MY_FREE_OK)) return;
            n_free++;

            /* Every so often, confirm a double free is caught. Only meaningful
             * when the freed block kept its header, i.e. it did not merge
             * backwards into a free predecessor (a forward merge keeps it). */
            if ((r >> 16) % 8 == 0 && find_payload_block(p) != NULL) {
                CHECK(FREE(p) == MY_FREE_DOUBLE);
            }
            live[slot].ptr = NULL;
            n_live--;
        }
    }

    /* Both paths must have been exercised, otherwise the test proves little. */
    CHECK(n_alloc_ok > 100);
    CHECK(n_free > 50);
    if (prof->expect_full) {
        CHECK(n_alloc_null > 0);      /* the heap did fill up at least once */
    }

    /* Free everything still live: the heap must collapse to one free block! */
    for (size_t i = 0; i < SLOTS; i++) {
        if (live[i].ptr == NULL) continue;
        CHECK(payload_filled(live[i].ptr, live[i].size, live[i].fill));
        CHECK(FREE(live[i].ptr) == MY_FREE_OK);
        live[i].ptr = NULL;
        n_live--;
    }
    CHECK(n_live == 0);
    CHECK(count_blocks() == 1);
    CHECK(first_block()->is_free && first_block()->size == TOTAL_PAYLOAD);

    printf("stress[%s]: %zu steps, %zu allocs ok, %zu allocs NULL (heap full), %zu frees\n",
           prof->name, steps, n_alloc_ok, n_alloc_null, n_free);
}

int main(void) {
#ifdef STRESS_STEPS
    const size_t steps = STRESS_STEPS;
#else
    const size_t steps = (size_t)HEAP_SIZE >= (1u << 20) ? 20000 : 4000;
#endif
    /* Three regimes (seeds are arbitrary nonzero constants):
     *  mixed  - requests up to HEAP_SIZE/8 (128 KiB on a 1 MiB heap), two
     *           allocs per free: the heap fills up thousands of times and
     *           fragments; exhaustion is required (expect_full).
     *  small  - requests up to HEAP_SIZE/1024 (1 KiB): many small blocks and
     *           long chain walks. 48 slots of <= 1 KiB can never fill the
     *           heap, so exhaustion is not required.
     *  sparse - large requests but two frees per alloc: the heap is mostly
     *           empty and almost every free coalesces with a neighbour. */
    const profile_t profiles[] = {
        /* name      seed         max_request       alloc/3  expect_full */
        { "mixed",   0x9E3779B9u, HEAP_SIZE / 8,    2,       true  },
        { "small",   0x2545F491u, HEAP_SIZE / 1024, 2,       false },
        { "sparse",  0x6A09E667u, HEAP_SIZE / 8,    1,       false },
    };

    printf("HEAP_SIZE=%zu ALIGNMENT=%zu HEADER_SIZE=%zu steps/profile=%zu\n",
           (size_t)HEAP_SIZE, (size_t)ALIGNMENT, (size_t)HEADER_SIZE, steps);

    for (size_t i = 0; i < sizeof profiles / sizeof profiles[0]; i++) {
        run_stress(&profiles[i], steps);
    }

    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
