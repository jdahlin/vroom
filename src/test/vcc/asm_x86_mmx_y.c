/* x86-64 inline asm with MMX operands: "y" (an 8-byte vector, held in an xmm register here) and mm0-mm7 clobbers,
   as pixman-mmx.c writes them (mmx_fill, mmx_blt); movq is the same in either register file. */
#include <string.h>

#ifdef __x86_64__
typedef long long m64 __attribute__((vector_size(8)));

static void blt(char *d, const char *s)
{
    __asm__("movq 0(%1), %%mm0\n movq 8(%1), %%mm1\n movq %%mm0, 0(%0)\n movq %%mm1, 8(%0)\n"
            :
            : "r"(d), "r"(s)
            : "memory", "%mm0", "%mm1");
}

static void fill(char *d, m64 f)
{
    m64 v1, v2;
    __asm__("movq %2, %0\n movq %2, %1\n" : "=&y"(v1), "=y"(v2) : "y"(f));
    __asm__("movq %1, (%0)\n movq %2, 8(%0)\n movq %3, 16(%0)\n"
            :
            : "r"(d), "y"(f), "y"(v1), "y"(v2)
            : "memory");
}
#endif

int main(void)
{
#ifdef __x86_64__
    char a[24] = {0}, b[16];
    for (int i = 0; i < 16; i++)
        b[i] = (char)(i + 1);
    blt(a, b);
    if (a[0] != 1 || a[15] != 16)
        return 1;
    m64 f = {0x0102030405060708LL};
    fill(a, f);
    if (a[0] != 8 || a[8] != 8 || a[16] != 8 || a[23] != 1)
        return 2;
#endif
    return 0;
}
