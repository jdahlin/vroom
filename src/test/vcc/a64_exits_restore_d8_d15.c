/* arm64: a function whose asm clobbers d8-d15, or that is preserve_all, saves vector registers in its prologue; every
   way out of it restores them: a return with an epilogue of its own, a sibling call, the end of the function (an arm64
   test: other targets return 0 at once) */
#include <stdio.h>

#if defined(__aarch64__)
#define NOINLINE __attribute__((noinline))
#define KEEPS_ALL __attribute__((noinline, preserve_all))

int calls;

NOINLINE int one(int x)
{
    calls += x;
    return x;
}
NOINLINE int two(int x)
{
    calls += 2 * x;
    return x + 1;
}
int (*volatile through)(int) = two;

/* returns with epilogues of their own */
NOINLINE int early(int a, int b)
{
    if (a > 5) {
        calls = b;
        return one(a) + 3;
    }
    __asm__ volatile("movi v8.2d, #0\n\tmovi v15.2d, #0" ::: "d8", "d15");
    if (b)
        return calls + 1;
    calls = one(b);
    __asm__ volatile("movi v9.2d, #0" ::: "d9");
    return calls * one(3);
}

NOINLINE int leaf(int a, int b)
{
    __asm__ volatile("movi v10.2d, #0" ::: "d10");
    if (a)
        return b;
    __asm__ volatile("movi v11.2d, #0" ::: "d11");
    return b + 1;
}

NOINLINE int sibling(int a, int b)
{
    __asm__ volatile("movi v8.2d, #0\n\tmovi v12.2d, #0" ::: "d8", "d12");
    if (a)
        return one(b);
    return two(b);
}

NOINLINE int sibling_through_pointer(int a, int b)
{
    __asm__ volatile("movi v13.2d, #0\n\tmovi v14.2d, #0" ::: "d13", "d14");
    if (a)
        return through(b);
    return a;
}

NOINLINE int many_registers(int a, int b)
{
    int c = one(a), d = one(b), e = one(a + b), f = one(a - b);

    __asm__ volatile("movi v8.2d, #0" ::: "d8");
    if (a)
        return one(c) + d + e + f + a + b;
    return one(d) - c - e - f - a - b;
}

KEEPS_ALL void all_early(int a, int b)
{
    __asm__ volatile("movi v8.2d, #0\n\tmovi v15.2d, #0" ::: "d8", "d15");
    if (a) {
        one(b);
        return;
    }
    if (b) {
        two(a);
        calls = 3;
        return;
    }
    one(7);
}

KEEPS_ALL void all_sibling(int a, int b)
{
    __asm__ volatile("movi v9.2d, #0" ::: "d9");
    if (a)
        all_early(b, a);
    else
        all_early(a, b);
}

/* function(a, b) with d8-d15 set: how many of them it changed */
NOINLINE int changed(void *function, int a, int b)
{
    unsigned long after[8];
    register int first __asm__("w0") = a;
    register int second __asm__("w1") = b;
    register void *callee __asm__("x9") = function;
    register unsigned long *to __asm__("x19") = after;
    int count = 0;

    __asm__ volatile(
        "movi v8.8b, #1\n\tmovi v9.8b, #1\n\tmovi v10.8b, #1\n\t"
        "movi v11.8b, #1\n\tmovi v12.8b, #1\n\tmovi v13.8b, #1\n\t"
        "movi v14.8b, #1\n\tmovi v15.8b, #1\n\tblr x9\n\t"
        "stp d8, d9, [x19]\n\tstp d10, d11, [x19, #16]\n\t"
        "stp d12, d13, [x19, #32]\n\tstp d14, d15, [x19, #48]"
        : "+r"(first), "+r"(second), "+r"(callee)
        : "r"(to)
        : "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x10", "x11", "x12", "x13",
          "x14", "x15", "x16", "x17", "lr", "v0", "v1", "v2", "v3", "v4", "v5",
          "v6", "v7", "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15",
          "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25",
          "v26", "v27", "v28", "v29", "v30", "v31", "memory", "cc");
    for (int k = 0; k < 8; k++)
        count += after[k] != 0x0101010101010101ul;
    return count;
}

int main(void)
{
    int all = 0;
    struct {
        const char *name;
        void *function;
    } functions[] = {{"early", early},
                     {"leaf", leaf},
                     {"sibling", sibling},
                     {"sibling_through_pointer", sibling_through_pointer},
                     {"many_registers", many_registers},
                     {"all_early", all_early},
                     {"all_sibling", all_sibling}};

    for (unsigned long k = 0; k < sizeof functions / sizeof functions[0]; k++)
        for (int way = 0; way < 6; way++) {
            int n = changed(functions[k].function, way / 2 * 3, way % 2);

            if (n)
                printf("%s(%d, %d) changed %d of d8-d15\n", functions[k].name,
                       way / 2 * 3, way % 2, n);
            all += n;
        }
    printf("%d\n", all);
    return all != 0;
}
#else
int main(void)
{
    printf("0\n");
    return 0;
}
#endif
