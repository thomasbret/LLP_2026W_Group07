/* Demo: shows the heap after each step (allocation, splitting, freeing,
 * coalescing, and error handling). Build with  make run  or, for a smaller
 * heap that is easier to read,  make HEAP_SIZE=4096 run  . */
#include <stdint.h>
#include <stdio.h>

#include "internal.h"
#include "my_alloc.h"

static void show(const char *title) {
    printf("\n== %s ==\n", title);
    heap_print();
    printf("heap_check() = %d\n", heap_check());
}

static void *demo_alloc(size_t size) {
    void *p = my_alloc(size);
    if (p == NULL) {
        printf("my_alloc(%zu) -> NULL\n", size);
    } else {
        size_t offset = (size_t)((unsigned char *)p - heap_base());
        printf("my_alloc(%zu) -> payload at offset %zu (%s)\n", size, offset,
               offset % ALIGNMENT == 0 ? "aligned" : "NOT ALIGNED");
    }
    return p;
}

static const char *free_status_name(my_free_status st) {
    switch (st) {
    case MY_FREE_OK:      return "MY_FREE_OK";
    case MY_FREE_NULL:    return "MY_FREE_NULL";
    case MY_FREE_INVALID: return "MY_FREE_INVALID";
    case MY_FREE_DOUBLE:  return "MY_FREE_DOUBLE";
    }
    return "UNKNOWN";
}

static void demo_free(const char *label, void *p) {
    my_free_status st = my_free(p);
    printf("my_free(%s) -> %s\n", label, free_status_name(st));
}
static void demo_large(void) {
    heap_init();
    void *x = demo_alloc(HEAP_SIZE / 4);
    void *y = demo_alloc(HEAP_SIZE / 4);
    void *z = demo_alloc(HEAP_SIZE / 4);

    demo_free("x", x);
    demo_free("z", z);
    demo_alloc(HEAP_SIZE / 2);
    show("large request fails, not enough free space");

    demo_free("y", y);
    show("after freeing y, it merges into one large block");

    demo_alloc(HEAP_SIZE / 2);
    show("now the large request works");
}
int main(void) {
    printf("HEAP_SIZE = %zu, ALIGNMENT = %zu, HEADER_SIZE = %zu\n",
           (size_t)HEAP_SIZE, (size_t)ALIGNMENT, (size_t)HEADER_SIZE);

    heap_init();
    show("after heap_init: one free block");

    demo_alloc(48);
    demo_alloc(1);
    demo_alloc(100);
    show("after 3 allocations: 1 and 100 are rounded up, the free block is split");

    printf("\n== invalid requests leave the heap unchanged ==\n");
    demo_alloc(0);
    printf("heap_check() = %d\n", heap_check());
    demo_alloc(SIZE_MAX);
    printf("heap_check() = %d\n", heap_check());
    demo_alloc(HEAP_SIZE);
    printf("heap_check() = %d\n", heap_check());

    printf("\n== filling the heap in chunks of HEAP_SIZE / 8 ==\n");
    while (demo_alloc(HEAP_SIZE / 8) != NULL) {
    }
    show("out of space: the next chunk no longer fits");

    /* Freeing, coalescing, reuse, and error handling. */
    heap_init();
    void *a = demo_alloc(64);
    void *b = demo_alloc(96);
    void *c = demo_alloc(64);
    void *d = demo_alloc(48);
    show("fresh heap with 4 allocations (split)");

    demo_free("a", a);
    demo_free("c", c);
    show("after freeing a and c: two isolated free blocks (no merge yet)");

    demo_free("b", b);
    show("after freeing b: a, b, and c merge into one larger free block");

    printf("\n== invalid and double frees leave the heap unchanged ==\n");
    int local = 0;
    demo_free("NULL", NULL);
    demo_free("&local", &local);
    demo_free("d + 1", (unsigned char *)d + 1);
    demo_free("a again", a);
    show("after rejected frees: heap is unchanged");

    void *e = demo_alloc(512);
    show("after my_alloc(512): too big for the merged free block, placed after d");

    void *reused = demo_alloc(200);
    show("after my_alloc(200): fits in and splits the merged free block");

    demo_free("d", d);
    demo_free("e", e);
    demo_free("reused", reused);
    show("after freeing d, e, and reused: back to one single free block");

    demo_large();
    printf("\nLarge block at first cannot be added due to lack of free space, then successfully allocated after freeing and merging.\n");

    return 0;
}
