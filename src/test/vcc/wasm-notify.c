/* memory.atomic.notify as written to an object and run: it takes an offset
 * (nobody waits, so it wakes none); a wait would trap, in memory that is not
 * shared, and is only assembled */
/* vcc-requires: os=emscripten */
/* vcc-flags: -matomics -mbulk-memory */
#include <stdio.h>

int word;
long long wide;

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 100)
        return __builtin_wasm_memory_atomic_wait32(&word, 0, -1) +
               __builtin_wasm_memory_atomic_wait64(&wide, 0, -1);
    printf("%d\n", (int)__builtin_wasm_memory_atomic_notify(&word, 1));
    return 0;
}
