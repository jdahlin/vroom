/* A fill whose pattern is 32 bytes stores a ymm register, in one join in front of the loop, with
 * AVX; without it two xmm stores.  Promotion holds the pattern as one vector of 16 bytes, and
 * Skia's memset16 to memset64 stored it twice for each of clang's stores: 1.42 times its
 * instructions (vir/pass/wide-stores.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: fill: vinsertf128
 * NO-TEXT: fill: leaq\t16\(%rdi\)
 * TEXT: fill: %ymm0, 32\(%rdi\)
 * NO-TEXT: fill: %xmm0, 16\(%rdi\)
 * NO-TEXT: narrow: ymm
 */
typedef unsigned Pattern __attribute__((vector_size(32)));

extern "C" {
__attribute__((target("avx"))) void fill(unsigned *p, unsigned x, int count)
{
    const Pattern w = {x, x, x, x, x, x, x, x};
    while (count >= 8) {
        __builtin_memcpy(p, &w, sizeof w);
        p += 8;
        count -= 8;
    }
}
void narrow(unsigned *p, unsigned x, int count)
{
    const Pattern w = {x, x, x, x, x, x, x, x};
    while (count >= 8) {
        __builtin_memcpy(p, &w, sizeof w);
        p += 8;
        count -= 8;
    }
}
}
