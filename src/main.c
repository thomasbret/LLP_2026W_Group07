/* Demo: shows the heap after each step. Build with  make run  or, for a
 * smaller heap that is easier to read,  make HEAP_SIZE=4096 run  .
 * Allocation part only; the my_free() part follows in Phase 3. */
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
    demo_alloc(SIZE_MAX);
    demo_alloc(HEAP_SIZE);

    printf("\n== filling the heap in chunks of HEAP_SIZE / 8 ==\n");
    while (demo_alloc(HEAP_SIZE / 8) != NULL) {
    }
    show("out of space: the next chunk no longer fits");

    return 0;
}
