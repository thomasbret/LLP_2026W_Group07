# Mini Allocator

A small memory allocator in C17, written for *Low-Level Programming* (194.190, TU Wien, 2026W), Group 07.

It manages its own fixed-size heap (a static byte array, 1 MiB by default), divides it into blocks, and hands out memory with `my_alloc()` and takes it back with `my_free()`. It never calls `malloc`. The point of the project is to show what a high-level language like Java or Python cannot do: treat raw bytes as data structures, compute addresses by hand, control alignment, and track free and used memory yourself.

## Public interface

Declared in [`include/my_alloc.h`](include/my_alloc.h):

| Function | What it does |
|---|---|
| `void heap_init(void)` | Resets the heap to one free block. Call it before anything else; calling it again discards all allocations. |
| `void *my_alloc(size_t size)` | Returns an aligned pointer to at least `size` usable bytes, or `NULL` (see [Error policy](#error-policy)). |
| `my_free_status my_free(void *ptr)` | Frees a block returned by `my_alloc` and merges it with free neighbours. Rejects invalid pointers without touching the heap. |
| `void heap_print(void)` | Prints every block (index, header offset, payload size, `FREE`/`USED`) and a summary line. |
| `int heap_check(void)` | Verifies all heap invariants. Returns `0` if the heap is consistent, otherwise an error code. |

## Build and run

Requires a C17 compiler (`gcc` or `clang`) and `make`, on Linux or macOS.

| Command | What it does |
|---|---|
| `make` | Builds the demo (`build/demo`). |
| `make run` | Builds and runs the demo. |
| `make step` | Runs the demo and pauses after each section until Enter is pressed. |
| `make test` | Builds and runs all three test suites: main tests, `my_free` checks and the stress test. |
| `make test-free` | Builds and runs only the `my_free` checks (`tests/test_free.c`). |
| `make test-stress` | Builds and runs only the random stress test (`tests/test_stress.c`). |
| `make debug` | Builds and runs all three test suites and the demo with AddressSanitizer and UndefinedBehaviorSanitizer. |
| `make clean` | Removes `build/`. |

Every target accepts a different heap size, for example a 4 KiB heap that makes the demo short and the heap easy to fill:

```sh
make HEAP_SIZE=4096 run
make HEAP_SIZE=4096 test
```

The stress test runs 20,000 random steps per profile by default (4,000 on heaps smaller than 1 MiB). For a longer run:

```sh
make STRESS_STEPS=500000 test-stress
```

Changing `HEAP_SIZE` or `STRESS_STEPS` between runs triggers a rebuild automatically. Everything is compiled with `-Werror`, so any compiler warning fails the build.

### The demo

`make run` (or `make HEAP_SIZE=4096 run` for short output) prints the heap with `heap_print()` after each step:

1. allocations of 48, 1 and 100 bytes, showing rounding and splitting
2. invalid requests (`0`, `SIZE_MAX`, more than the heap) that return `NULL`
3. filling the heap until it is full
4. on a fresh heap: freeing blocks and watching three neighbours merge into one
5. invalid and double frees, which are rejected and leave the heap unchanged
6. freeing the last block, so one free block is left
7. a large request that fails, then fits after the blocks around it are freed and merged

In the heap tables, `header` is where a block's header starts and `size` is the payload size. For presenting, `make HEAP_SIZE=4096 step` pauses after each section.

### On Windows (without gcc/make)

Install and start [Docker Desktop](https://www.docker.com/products/docker-desktop/), then run in PowerShell from the project folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\docker-check.ps1                    # all checks
powershell -ExecutionPolicy Bypass -File .\docker-check.ps1 run HEAP_SIZE=4096 # the demo
powershell -ExecutionPolicy Bypass -File .\docker-check.ps1 step HEAP_SIZE=4096 # the demo, step by step
```

The script builds and runs everything in a `gcc:14` Linux container. It ends with `All checks passed.` or lists the failed checks.

## Design

### Block layout

The heap is one static byte array. The union with `max_align_t` makes its start suitably aligned for any type:

```c
static union {
    max_align_t alignment;
    unsigned char bytes[HEAP_SIZE];
} heap_storage;
```

The array is divided into blocks that lie back to back. Each block is a header followed by the payload the user gets. There are no footers. Example with a 4 KiB heap on x86-64:

```
heap[0]                                                          heap + HEAP_SIZE
|  header  |    payload     |  header  | payload |  header  |   payload    |
|  32 B    |    48 B USED   |  32 B    | 16 B    |  32 B    | 3936 B FREE  |
^ block 0  ^ returned by    ^ block 1             ^ block 2
             my_alloc()
```

```c
typedef struct block {
    size_t        size;     /* payload size in bytes, a multiple of ALIGNMENT */
    struct block *next;     /* next block in memory, NULL for the last one */
    uint32_t      magic;    /* BLOCK_MAGIC (0xA110CA7E), to detect corruption */
    bool          is_free;
} block_t;
```

- `ALIGNMENT` is `_Alignof(max_align_t)`. Every payload size is rounded up to a multiple of it, so every pointer `my_alloc` returns is aligned for any type.
- `HEADER_SIZE` is `sizeof(block_t)` rounded up to `ALIGNMENT`, so payloads stay aligned.
- Both depend on the platform: on x86-64, `ALIGNMENT` is 16 and `HEADER_SIZE` is 32. On Apple Silicon, `ALIGNMENT` is 8 and `HEADER_SIZE` is 24. The code and the tests never hard-code these numbers.
- Converting between a block and its payload is plain pointer arithmetic: `payload = (unsigned char *)block + HEADER_SIZE`.

### Allocation: first fit and splitting

`my_alloc(size)`:

1. Rejects `0` and sizes above `SIZE_MAX - (ALIGNMENT - 1)`, before rounding, because rounding them up would overflow.
2. Rounds `size` up to a multiple of `ALIGNMENT`.
3. **First fit:** walks the blocks from the start and takes the first free block that is large enough.
4. **Split:** if the leftover space can hold a new header plus at least `MIN_PAYLOAD` (= `ALIGNMENT`) bytes, the block is split and the rest becomes a new free block. Otherwise the whole block is handed out, slightly larger than requested.

```
before:  |  hdr  |                   free 4064                      |
my_alloc(100) → rounded to 112
after:   |  hdr  | used 112 |  hdr  |          free 3920            |
```

### Freeing: pointer validation and coalescing

`my_free(ptr)` first checks that `ptr` really is the start of a payload. It walks the block chain and compares each payload address with `ptr` using `==`. It never reads a header computed from the caller's pointer, which could be anywhere. It also uses no `<` or `>` comparisons, because ordering pointers into different objects is undefined behaviour in C.

If the pointer is valid and the block is in use, the block is marked free and **coalesced** with its free neighbours:

1. If the next block is free, it is absorbed: `size += HEADER_SIZE + next->size`.
2. The previous block is found by walking from the start. If it is free, the current block is absorbed into it the same way.

This keeps the heap free of adjacent free blocks, so free space does not fragment into pieces that are each too small.

```
before:  | used A |  FREE  | used B |  FREE  |
my_free(B)
after:   | used A |            FREE         |      (three blocks became one)
```

### Invariants

`heap_check()` verifies these after any operation:

1. The first block starts at `heap[0]`.
2. Every payload size is a multiple of `ALIGNMENT` and at least `MIN_PAYLOAD`.
3. Every block's `next` points directly behind its payload. The last block ends exactly at the heap end and has `next == NULL`.
4. Every header has the correct magic number.
5. No block extends past the end of the heap.
6. No two neighbouring blocks are both free.
7. Headers and payloads together cover exactly `HEAP_SIZE` bytes.

It checks that each block fits before computing the next address, so it cannot be led outside the heap by a corrupted header.

## Error policy

The allocator never prints and never aborts. It reports problems through return values and leaves the heap unchanged:

| Call | Result |
|---|---|
| `my_alloc(0)` | `NULL` |
| `my_alloc(size)` with `size` too large to round up safely | `NULL` |
| `my_alloc(size)` with no free block large enough | `NULL` |
| `my_free(ptr)` on a valid, used block | `MY_FREE_OK` |
| `my_free(NULL)` | `MY_FREE_NULL` |
| `my_free(ptr)` where `ptr` is not a payload start (outside the heap, mid-payload, a header) | `MY_FREE_INVALID` |
| `my_free(ptr)` on an already free block | `MY_FREE_DOUBLE` |

## Testing

- `tests/test_main.c` (20 tests): allocation, rounding, alignment, splitting (including exactly at the split threshold), zero and too-large sizes, exhaustion, first and last block, corruption detection by `heap_check()`, freeing and reuse, merging with the next, the previous and both neighbours, a request that only succeeds after a merge, and all `my_free` error cases. `heap_check()` runs after every single operation.
- `tests/test_free.c`: `my_free` with `NULL`, unrelated pointers, mid-payload pointers, header pointers, overwritten headers, and double frees.
- `tests/test_stress.c`: three profiles of 20,000 random `my_alloc`/`my_free` steps each, checked against a reference model of up to 48 live allocations. Every payload is filled with its own byte pattern and verified before it is freed, so overlapping blocks are caught. Along the way it also frees pointers into the middle of a payload, which must return `MY_FREE_INVALID`, and frees blocks a second time, which must return `MY_FREE_DOUBLE`. The profiles cover a heap that keeps filling up and fragmenting, many small blocks, and a mostly empty heap where almost every free merges. A fixed-seed random generator makes every run identical, so a failure can be reproduced from the printed profile and step. At the end everything is freed and the heap must be one free block again.
- "Heap unchanged" is checked byte for byte by comparing a copy of the whole heap.
- Expected sizes and offsets are computed from `HEADER_SIZE` and `ALIGNMENT`, so the tests pass on any platform and any `HEAP_SIZE` of at least 4 KiB.
- `make debug` runs all three test suites and the demo under AddressSanitizer and UndefinedBehaviorSanitizer.

## Known limitations

- `my_free` is O(n) in the number of blocks: validating the pointer and finding the previous block both walk the chain. Real allocators avoid this with boundary tags (a footer per block) or free lists.
- Interpreting heap bytes as `block_t` is technically undefined behaviour under C's strict aliasing rules. We compile with `-fno-strict-aliasing` (GCC/Clang) instead. A strictly portable version would copy headers in and out with `memcpy`.
- The heap size is fixed at compile time and the heap cannot grow.
- Not thread-safe.
- The magic number is a debugging aid, not proof that a block is valid.

## Project structure

```
include/my_alloc.h   public interface
src/internal.h       block_t, constants, internal helpers
src/heap.c           heap storage, heap_init
src/alloc.c          my_alloc: first fit, splitting
src/free.c           my_free: pointer validation
src/coalesce.c       merging free neighbours
src/heap_check.c     invariant checker
src/heap_print.c     heap view
src/main.c           demo
tests/               test suites
docker-check.ps1     build and test in Docker (Windows)
```

## Who did what

| Part | Who |
|---|---|
| Heap storage, headers, `heap_check` | Thomas |
| `my_alloc` (first fit, splitting) | Bori |
| Build system, `heap_print`, allocation tests, allocation part of the demo, Docker script | Kevin |
| `my_free`, pointer validation | Mikel |
| Coalescing | Peter |
| Free and merge tests, free/merge part of the demo | Jurgen |
| Stress test, `-Werror`, coalescing follow-ups | Gordan |
| README, diagrams, slides | Kevin |
