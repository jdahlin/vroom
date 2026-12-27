/* FLT_ROUNDS is 1 where nothing changed the rounding mode, and on x86-64
   follows the x87 control word.  Why: the function it was in was left out of
   the object, with no message (CPython's PyFloat_GetInfo). */
#include <float.h>
#include <stdio.h>

int rounds(void)
{
    return __builtin_flt_rounds();
}

int main(void)
{
    printf("%d %d %d\n", FLT_ROUNDS, rounds(), __builtin_flt_rounds() + 1);
#if defined __x86_64__ && defined __SSE2__
    static const int expected[4] = {1, 3, 2, 0};
    unsigned short before;
    __asm__ volatile("fnstcw %0" : "=m"(before));
    for (int mode = 0; mode < 4; mode++) {
        unsigned short word = (before & ~0xc00) | mode << 10;
        __asm__ volatile("fldcw %0" : : "m"(word));
        int read = rounds();
        __asm__ volatile("fldcw %0" : : "m"(before));
        if (read != expected[mode])
            printf("mode %d: %d\n", mode, read);
    }
#endif
    return 0;
}
