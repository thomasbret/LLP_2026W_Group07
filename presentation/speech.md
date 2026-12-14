# Speech text (a suggestion, change your part as you like)

About 130 words per minute. Times are from the speaker split.

---

## Slide 1: Title (Thomas, 0:15)

Hi, we are Group 07. Our project is a mini memory allocator in C: our own versions of malloc and free, called my_alloc and my_free, working on a fixed heap.

## Slide 2: What we built (Thomas, 0:45)

The idea is simple. Our whole heap is one static byte array of 1 MiB. We never call malloc or ask the operating system for memory.

my_alloc hands out blocks from this array, always correctly aligned. my_free gives them back and merges neighbouring free space. On top of that we have two helpers:
heap_print, which shows every block, and heap_check, which verifies that the heap is consistent. We run heap_check after every single step in our tests.

## Slide 3: Block layout (Thomas, 1:30)

Here you see how the heap is organised. We show a 4 KiB heap here, the same size as in the demo, because with the real 1 MiB heap these blocks would be too thin to
see.

The byte array is cut into blocks. Every block starts with a header, followed by the payload, which is the memory the user actually gets. my_alloc returns a pointer
to the payload, so here the heap start plus 32.

The header stores four things: the size of the payload, a pointer to the next block, a magic number, and a flag that says whether the block is free. That is 21 bytes
of data. The compiler pads the struct to 24 bytes, and we round it up to 32, so that every payload behind a header starts at a multiple of 16. I will explain on the
next slide why that matters.

The magic number is our safety net. If someone writes past the end of their block and overwrites the next header, heap_check sees that the magic number is wrong.

## Slide 4: my_alloc (Bori, 1:15)

my_alloc works in four steps.

First, it rejects invalid requests: size 0, and sizes so large that rounding them up would overflow.

Second, it rounds the size up to a multiple of 16. Why? The CPU expects data at certain addresses. An 8 byte number should start at a multiple of 8, and some
instructions, for example SSE instructions for doubles, need 16. If the address is wrong, the program gets slower or even crashes, and in C it is undefined
behaviour. malloc guarantees an address that works for every type, so we do the same. If the heap starts aligned, every header is 32 bytes and every payload size is
a multiple of 16, then every header and every payload stays aligned.

Third, it walks the block list from the start and takes the first free block that is big enough. That is called first fit.

Fourth, if that block is much bigger than needed, we split it. You see this in the picture: my_alloc(100) is rounded up to 112. The front part becomes the used
block, and at offset 144 we write a new header, so the rest becomes a new free block. We only split if the rest has room for a header plus at least 16 bytes.
Otherwise we hand out the whole block.

## Slide 5: my_free (Mikel, 1:15)

my_free gets a pointer from the user, and that pointer could be anything. The caller has to pass back exactly the pointer my_alloc returned, so the start of the
payload, not the header.

The simple solution would be to go 32 bytes back and read the header there. But if the pointer is wrong, we would read random memory. So instead we walk the block
list. Every header has a next pointer to the following block, so starting at the beginning of the heap we can visit every block, until next is NULL. For each block
we check if its payload starts exactly at the given pointer. Only then the pointer is ours. We only compare with ==, because less than or greater than between
unrelated pointers is undefined behaviour.

The table shows what my_free returns: NULL, an invalid pointer, a pointer into the middle of a block, a double free, and finally a valid free. In all error cases the
heap stays completely untouched.

## Slide 6: Merging (Peter, 0:50)

Without merging, the heap would break into many small free pieces. Each would be too small for a bigger request, even though the total free space would be enough.

Merging happens inside my_free. As you see in the code, after all checks passed, my_free marks the block as free and calls coalesce. coalesce checks both neighbours.
If the next block is free, B absorbs it. If the previous block is free, it absorbs B. In this example, three blocks become one block of 3984 bytes, and the old
headers simply become free space. Because we merge every time, two free blocks are never next to each other.

## Slide 7: heap_check (Gordan, 1:00)

heap_check is how we know the heap is still correct. It walks all blocks and checks these seven rules: the first block starts at the beginning, sizes are aligned,
every next pointer is exactly behind its payload, every header has the magic number, nothing runs past the end, no two free blocks are neighbours, and all blocks
together cover exactly the heap.

The magic number is one fixed constant, 0xA110CA7E, which reads a bit like "allocate". Every header gets it when it is created. If heap_check finds a different
value, something wrote over that header.

To test heap_check itself, we break the heap on purpose, for example we overwrite a magic number, and check that it reports the right error. We also make sure that a
failed call changes nothing: we copy the whole heap before the call and compare it byte by byte afterwards.

## Slide 8: Stress test (Gordan, 1:00)

Hand written tests only cover the cases we think of. So we also have a random stress test.

It makes thousands of random my_alloc and my_free calls and keeps a model of every live block. Each block is filled with its own byte pattern, and before freeing
it we check that the pattern is still intact. If two blocks overlapped, we would see it immediately.

We run three profiles: one where the heap keeps filling up, one with many tiny blocks, and one where almost everything gets freed and merged. The seed is fixed, so
every failure can be reproduced exactly.

In total that is 20 tests, 60,000 random steps and around 200,000 checks, with zero failures, also under AddressSanitizer and UndefinedBehaviorSanitizer.

## Slide 9: What Java or Python cannot do (Kevin, 1:45)

Now to the question of why this has to be written in C.

First, we treat raw bytes as a struct. We take an address inside our byte array and simply say: here is a block header. In Java or Python, memory is only reachable
through objects. You cannot say "these bytes are now a header".

Second, we compute addresses ourselves. The payload is the block address plus 32. That is pointer arithmetic, and Java and Python do not have it.

Third, we control alignment and padding. We use max_align_t to align the heap, and we pad the header to exactly 32 bytes. In Java or Python, the runtime decides
how objects are laid out in memory.

Fourth, we decide when memory is reused. As soon as my_free returns, that block can be handed out again. In Java or Python the garbage collector decides that, and
you cannot free memory yourself.

And last, C does not protect us. In Java or Python a bad index throws an exception. In C, a mistake does not crash, it is undefined behaviour. So we have to avoid
it ourselves, which brings me to the next slide.

## Slide 10: Undefined behaviour (Kevin, 1:15)

These are four kinds of undefined behaviour we had to avoid. None of them give a compiler warning.

Strict aliasing: our heap is a byte array, but we read it through a block_t pointer. Strictly speaking, that is undefined, and the compiler is allowed to optimise as
if it never happens. We turn this rule off with the GCC flag -fno-strict-aliasing. Fully portable C would copy each header in and out with memcpy.

Integer overflow: if someone asks for SIZE_MAX bytes, rounding up to 16 wraps around to 0, and we would hand out a tiny block. So my_alloc checks the size before
rounding.

Comparing pointers: as Mikel said, less than and greater than between unrelated pointers are undefined. Equality is always allowed, so we only use ==.

Untrusted pointers: we never read a header from a pointer the user gives us before we have found it in the block list, as Mikel showed.

## Slide 11: Live demo (Jurgen, 2:15)

Let me show it live. We use a 4 KiB heap, so every block fits on the screen. The sections have the same numbers as the steps on the slide.

(run docker-check.ps1 step HEAP_SIZE=4096, press Enter after each section)

1: we allocate 48, 1 and 100 bytes. 1 is rounded up to 16 and 100 to 112, and the free block at the end is what is left after splitting. In the table, "header" is
where each block starts, and my_alloc returns the address 32 bytes later.

2: size 0, SIZE_MAX and a size bigger than the heap all return NULL, and the heap is unchanged.

3: we allocate 512 bytes until nothing fits anymore. The last block has 528 bytes, because the 16 bytes left over were too small to split off.

4: the important part. On a new heap we allocate a, b, c and d, and free a and c. We get two separate free blocks, because b is still in between. Now we free b, and
all three merge into one free block of 288 bytes.

5: NULL, a pointer to a local variable, a pointer into the middle of d, and freeing a a second time. Everything is rejected, the heap is unchanged.

6: we free d, and everything merges into one free block again.

7: three blocks of 1 KiB, we free the outer two. Almost 3 KiB are free, but a request for 2 KiB fails, because y splits the free space. After freeing y, everything
merges and the same request works.

(If the demo fails: "Here is the output from the slide" and explain the two tables.)

## Slide 12: Limits and real allocators (Jurgen, 1:00)

Our allocator is simple on purpose, and it has limits. Real allocators like glibc's malloc solve them.

my_free walks every block, which is O(n). glibc stores the size again at the end of each block, a footer, so free can find both neighbours in constant time.

Searching also walks every block. Real allocators keep separate lists of only the free blocks, sorted into bins by size.

First fit fragments the heap. Best fit within size classes keeps fragmentation low.

Our heap is fixed at 1 MiB. glibc grows the heap with brk and gives very large blocks their own memory with mmap.

And we only support one thread. glibc gives each thread its own arena, so threads don't block each other.

## Slide 13: Questions (everyone)

Thank you. We are happy to answer your questions.

---

## Likely questions for slides 9 and 10

- **Why not memcpy instead of -fno-strict-aliasing?** It would be fully portable, but every header access would need a copy in and out, which makes the code much harder to read. For a fixed compiler, the flag is the simpler choice.
- **Why is `<` between pointers undefined?** The C standard only defines `<` for pointers into the same array or object. A random user pointer is usually not inside our heap, so the comparison would be undefined. `==` is defined for any two pointers.
- **What does max_align_t do?** It is the type with the strictest alignment. Putting the byte array in a union with it makes the array start at an address aligned for any type.
- **Why exactly 32 bytes of header?** The fields are 21 bytes. The compiler pads the struct to 24, because its size must be a multiple of its 8 byte alignment. We round up to 32 so the payload behind it is aligned to 16. On Apple Silicon, alignment is 8, so the header stays 24.
- **Why wraps ALIGN_UP(SIZE_MAX) to 0?** ALIGN_UP adds 15 and then clears the lowest 4 bits. SIZE_MAX + 15 overflows and wraps around to 14, and clearing the bits gives 0. Unsigned overflow is defined in C, but the result is wrong for us.
