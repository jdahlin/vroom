/* vcc-skip-vflags: -fno-vir (the direct emitter has no floating-point asm operands) */
/* arm64 asm through VIR: clobbers of x18, fp, lr and d8-d15 (the frame
   saves what the caller keeps), vector outputs of asm goto, and 30 operands
   (an arm64 test: other targets return 0 at once) */
#include <stdio.h>

#if defined(__aarch64__)
typedef int v4si __attribute__((vector_size(16)));

__attribute__((noinline)) double keep_d8(double x)
{
    __asm__ volatile("fmov d8, xzr\n\tfmov d9, xzr" ::: "d8", "v9");
    return x * 2;
}

/* d8 across a call of keep_d8, in the bits of an integer (this function's
   own d8 saved for its asm's clobber) */
__attribute__((noinline)) long d8_after_call(void)
{
    long r;
    __asm__ volatile("fmov d8, #1.5\n\tfmov d0, #1.0\n\tbl keep_d8\n\t"
                     "fmov %0, d8"
                     : "=r"(r)
                     :
                     : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8",
                       "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16",
                       "x17", "lr", "v0", "v1", "v2", "v3", "v4", "v5", "v6",
                       "v7", "d8", "v16", "v17", "v18", "v19", "v20", "v21",
                       "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29",
                       "v30", "v31", "memory", "cc");
    return r;
}

__attribute__((noinline)) int clobber_lr(int x)
{
    __asm__ volatile("mov x30, #0" ::: "lr");
    return x + 1;
}

/* fp in a function without a frame record: saved and restored (clang's) */
__attribute__((noinline)) int clobber_fp(int x)
{
    __asm__ volatile("mov x29, #0" ::: "fp");
    return x + 2;
}

/* fp clobbered in a function with a frame record (it calls, it has an
   array): x29 kept on the stack around the text */
__attribute__((noinline)) void fill(long *p)
{
    p[3] = 40;
}

__attribute__((noinline)) long clobber_fp_call(long x)
{
    long b[4] = {x};

    fill(b);
    __asm__ volatile("mov x29, #0" ::: "fp");
    return b[0] + b[3];
}

__attribute__((noinline)) int clobber_x18(int x)
{
    __asm__ volatile("" ::: "x18");
    return x + 3;
}

__attribute__((noinline)) double goto_double(double x, int jump)
{
    double y;
    asm goto("fadd %d0, %d1, %d1\n\tcbnz %w2, %l3"
             : "=w"(y)
             : "w"(x), "r"(jump)
             :
             : out);
    return y + 1;
out:
    return y + 100;
}

__attribute__((noinline)) int goto_vector(const v4si *ap, int jump, v4si *out)
{
    v4si r, a = *ap;
    asm goto("add %0.4s, %1.4s, %1.4s\n\tcbnz %w2, %l3"
             : "=w"(r)
             : "w"(a), "r"(jump)
             :
             : taken);
    *out = r;
    return 0;
taken:
    *out = r;
    return 1;
}

__attribute__((noinline)) long many(long a)
{
    long o0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13, o14;
    __asm__("mov %0, %15\n\tadd %1, %15, #1\n\tadd %2, %15, #2\n\t"
            "add %3, %15, #3\n\tadd %4, %15, #4\n\tadd %5, %15, #5\n\t"
            "add %6, %15, #6\n\tadd %7, %15, #7\n\tadd %8, %15, #8\n\t"
            "add %9, %15, #9\n\tadd %10, %15, #10\n\tadd %11, %15, #11\n\t"
            "add %12, %15, #12\n\tadd %13, %15, #13\n\tadd %14, %15, #14"
            : "=&r"(o0), "=&r"(o1), "=&r"(o2), "=&r"(o3), "=&r"(o4),
              "=&r"(o5), "=&r"(o6), "=&r"(o7), "=&r"(o8), "=&r"(o9),
              "=&r"(o10), "=&r"(o11), "=&r"(o12), "=&r"(o13), "=&r"(o14)
            : "r"(a), "i"(0), "i"(1), "i"(2), "i"(3), "i"(4), "i"(5), "i"(6),
              "i"(7), "i"(8), "i"(9), "i"(10), "i"(11), "i"(12), "i"(13));
    return o0 + o1 + o2 + o3 + o4 + o5 + o6 + o7 + o8 + o9 + o10 + o11 + o12 +
           o13 + o14;
}

int main(void)
{
    int fail = 0;
    v4si a = {1, 2, 3, 4}, r;

    fail |= keep_d8(1.5) != 3.0 || d8_after_call() != 0x3ff8000000000000;
    fail |= clobber_lr(1) != 2;
    fail |= clobber_fp(1) != 3 || clobber_fp_call(2) != 42;
    fail |= clobber_x18(1) != 4;
    fail |= goto_double(2.0, 0) != 5.0 || goto_double(2.0, 1) != 104.0;
    fail |= goto_vector(&a, 0, &r) != 0 || r[0] != 2 || r[3] != 8;
    fail |= goto_vector(&a, 1, &r) != 1 || r[1] != 4 || r[2] != 6;
    fail |= many(10) != 15 * 10 + 105;
    printf("%d\n", fail);
    return fail;
}
#else
int main(void)
{
    printf("0\n");
    return 0;
}
#endif
