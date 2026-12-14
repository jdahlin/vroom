/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Vector splats of constants inside loops (made once in front of the loop at -O2,
   -fhoist-loop-constants): two equal ones shared, different lane types apart, more than
   the step takes, and a loop with a call (left alone). */
int printf(const char *, ...);

typedef int v4 __attribute__((vector_size(16)));
typedef short v8 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));

__attribute__((noinline)) static v4 sums(const v4 *a, int n)
{
    v4 acc = {0, 0, 0, 0}, acc2 = {0, 0, 0, 0};
    for (int i = 0; i < n; i++) {
        acc += a[i] * 3;         /* splat 3 */
        acc2 += (a[i] ^ 5) * 3;  /* splat 5, splat 3 again */
    }
    return acc + acc2;
}

__attribute__((noinline)) static v8 shorts(const v8 *a, int n)
{
    v8 acc = {0};
    for (int i = 0; i < n; i++)
        acc = (acc + a[i] + 1) * 7 - 2 + (a[i] & 9) - (a[i] | 11) + (acc >> 1);
    return acc;
}

__attribute__((noinline)) static f4 floats(const f4 *a, int n)
{
    f4 acc = {0};
    for (int i = 0; i < n; i++)
        acc = acc * 0.5f + a[i] * 1.5f;
    return acc;
}

static int calls;
__attribute__((noinline)) static void tick(void) { calls++; }

__attribute__((noinline)) static v4 with_call(const v4 *a, int n)
{
    v4 acc = {0};
    for (int i = 0; i < n; i++) {
        acc += a[i] + 4;
        tick();
    }
    return acc;
}

int main(void)
{
    v4 a[9];
    v8 s[9];
    f4 f[9];
    long t = 0;

    for (int i = 0; i < 9; i++) {
        a[i] = (v4){i, -i, 3 * i + 1, 100 - i};
        s[i] = (v8){(short)i, 2, (short)-i, 7, (short)(i * i), 0, 9, (short)(30 - i)};
        f[i] = (f4){(float)i, 0.25f * i, -1.0f, 2.0f};
    }
    v4 r = sums(a, 9), w = with_call(a, 9);
    v8 q = shorts(s, 9);
    f4 g = floats(f, 9);
    for (int k = 0; k < 4; k++)
        t = t * 31 + r[k] + w[k] + (long)(g[k] * 64);
    for (int k = 0; k < 8; k++)
        t = t * 7 + q[k];
    printf("%ld %d\n", t, calls);
    return 0;
}
