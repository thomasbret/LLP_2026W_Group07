/* Demo: shows the allocator working in 7 short sections that match the
 * steps on the demo slide.
 *
 *   make HEAP_SIZE=4096 run    everything at once
 *   make HEAP_SIZE=4096 step   pauses after each section until Enter is pressed
 *
 * In the heap tables, "header" is the offset where a block's header starts
 * and "size" is the payload size. my_alloc returns heap + header + 32. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "internal.h"
#include "my_alloc.h"

static int step_mode = 0;

static void pause_here(void) {
    if (!step_mode)
        return;
    printf("\n[press Enter]");
    fflush(stdout);
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {
    }
}

static void section(const char *title) {
    pause_here();
    printf("\n== %s\n", title);
}

static void show(void) {
    heap_print();
    printf("heap_check() = %d\n", heap_check());
}

static void *demo_alloc(const char *name, size_t size) {
    void *p = my_alloc(size);
    if (p == NULL)
        printf("%s = my_alloc(%zu) -> NULL\n", name, size);
    else
        printf("%s = my_alloc(%zu) -> heap + %zu\n", name, size,
               (size_t)((unsigned char *)p - heap_base()));
    return p;
}

static void try_alloc(const char *label, size_t size) {
    void *p = my_alloc(size);
    printf("my_alloc(%s) -> %s\n", label, p == NULL ? "NULL" : "not NULL (wrong!)");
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
    printf("my_free(%s) -> %s\n", label, free_status_name(my_free(p)));
}

int main(int argc, char **argv) {
    step_mode = argc > 1 && strcmp(argv[1], "--step") == 0;
    printf("Heap: %zu bytes, header: %zu bytes, alignment: %zu\n",
           (size_t)HEAP_SIZE, (size_t)HEADER_SIZE, (size_t)ALIGNMENT);

    section("1. Allocate 48, 1 and 100 bytes");
    heap_init();
    demo_alloc("p1", 48);
    demo_alloc("p2", 1);
    demo_alloc("p3", 100);
    show();

    section("2. Invalid requests return NULL");
    try_alloc("0", 0);
    try_alloc("SIZE_MAX", SIZE_MAX);
    try_alloc("HEAP_SIZE", HEAP_SIZE);
    show();

    section("3. Fill the heap until it is full");
    while (demo_alloc("chunk", HEAP_SIZE / 8) != NULL) {
    }
    show();

    section("4. Free blocks and watch them merge");
    heap_init();
    printf("(new heap)\n");
    void *a = demo_alloc("a", 64);
    void *b = demo_alloc("b", 96);
    void *c = demo_alloc("c", 64);
    void *d = demo_alloc("d", 48);
    show();
    demo_free("a", a);
    demo_free("c", c);
    show();
    demo_free("b", b);
    show();

    section("5. Invalid and double frees are rejected");
    int local = 0;
    demo_free("NULL", NULL);
    demo_free("&local", &local);
    demo_free("d + 1", (unsigned char *)d + 1);
    demo_free("a", a);
    show();

    section("6. Free the last block: one free block again");
    demo_free("d", d);
    show();

    section("7. A large request only fits after a merge");
    heap_init();
    printf("(new heap)\n");
    void *x = demo_alloc("x", HEAP_SIZE / 4);
    void *y = demo_alloc("y", HEAP_SIZE / 4);
    void *z = demo_alloc("z", HEAP_SIZE / 4);
    demo_free("x", x);
    demo_free("z", z);
    demo_alloc("big", HEAP_SIZE / 2);
    show();
    demo_free("y", y);
    demo_alloc("big", HEAP_SIZE / 2);
    show();

    pause_here();
    printf("\n");
    return 0;
}
