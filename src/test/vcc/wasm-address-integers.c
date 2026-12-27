/* an address in an integer of its size is constant data, 4 bytes on wasm32
 * (musl's sbrk.c): plain, offset, in a record and compared with the run
 * time's */
/* vcc-requires: os=emscripten */
#include <stdint.h>
#include <stdio.h>

extern int object[4];
struct holder {
    char c;
    uintptr_t at;
    char d;
};
static uintptr_t plain = (uintptr_t)&object;
static const uintptr_t third = (uintptr_t)&object[1] + 4;
static struct holder held = {1, (uintptr_t)(object + 3), 2};
static uintptr_t function = (uintptr_t)&puts;
static void *back = (void *)(uintptr_t)&object[2];
int object[4] = {10, 11, 12, 13};

int main(void)
{
    printf("%d %d %d\n", *(int *)plain, *(int *)third, *(int *)held.at);
    printf("%d %d %d\n", held.c, held.d, *(int *)back);
    ((int (*)(const char *))function)("called");
    return 0;
}
