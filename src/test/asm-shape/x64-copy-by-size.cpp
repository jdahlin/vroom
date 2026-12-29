/* A switch with a memcpy for each small size and one for the others is one
 * memcpy (default-cases): V8's MemCopy, which was a jump table of 17 ways.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z4copyPvPKvm: memcpy: 1
 * COUNT: _Z4copyPvPKvm: cmp|\(%rsi\): 0
 */
void copy(void *to, const void *from, unsigned long size)
{
    switch (size) {
    case 0: return;
    case 1: __builtin_memcpy(to, from, 1); return;
    case 2: __builtin_memcpy(to, from, 2); return;
    case 3: __builtin_memcpy(to, from, 3); return;
    case 4: __builtin_memcpy(to, from, 4); return;
    case 8: __builtin_memcpy(to, from, 8); return;
    default: __builtin_memcpy(to, from, size); return;
    }
}
