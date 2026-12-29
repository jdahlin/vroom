// memory-calls: a memcpy call whose length becomes a constant once inlined is the copy.
// Why: Skia's skvx::Vec copies its initializer list with memcpy(vals, list, min(size, N) * 4).
// The call was made for 16 bytes, and every object whose address it took stayed in memory.
// ROW: memory-calls-again
// LEVEL: -O1
// STAGE: memory-calls-again
// CHECK: known: memcpy v\d+, v\d+, 12
// CHECK-NOT: known: call
// CHECK-NOT: none: call
// CHECK-NOT: none: memcpy
// Never: a length that is not known, one too long to be moves, the program's own memcpy.
// CHECK: unknown: call
// CHECK: large: call
// The result is read: it is the destination.
// CHECK-NOT: read: call
typedef __SIZE_TYPE__ size_t;
void *memcpy(void *, const void *, size_t);
static inline __attribute__((always_inline)) void copy(void *to, const void *from, size_t n, size_t most)
{
    if (n > most)
        n = most;
    memcpy(to, from, n * 4);
}
void known(void *to, const void *from)
{
    copy(to, from, 3, 4);
}
void none(void *to, const void *from)
{
    copy(to, from, 0, 4);
}
void unknown(void *to, const void *from, size_t n)
{
    copy(to, from, n, 4);
}
void large(void *to, const void *from)
{
    copy(to, from, 100, 200);
}
void *read(void *to, const void *from, size_t n)
{
    n = 16;
    return memcpy(to, from, n);
}
