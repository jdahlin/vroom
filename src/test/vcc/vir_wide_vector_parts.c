/* Vectors wider than the function's registers: an operation on 64 bytes in
 * an AVX2 function is two ymm operations, each stored at its own offset; and
 * by value (System V), a 32- or 64-byte vector without AVX is an argument in
 * memory and a result in xmm0 and on, one of 128 bytes a result through the
 * hidden pointer. */
int printf(const char *, ...);
typedef long long v8d __attribute__((vector_size(64)));
typedef int v8i __attribute__((vector_size(32)));
typedef int v16i __attribute__((vector_size(64)));
typedef int v32i __attribute__((vector_size(128)));
#define NI __attribute__((noinline))
#ifdef __x86_64__
NI __attribute__((target("avx2"))) static void twice(const v8d *a, v8d *r)
{
    *r = *a + *a;
}
#else
NI static void twice(const v8d *a, v8d *r) { *r = *a + *a; }
#endif
NI static v8i add8(v8i a, v8i b) { return a + b; }
NI static v16i add16(v16i a, int k, v16i b) { return a + k * b; }
NI static v32i add32(v32i a, v32i b) { return a - b; }
int main(void)
{
    v8d a = {1, 2, 3, 4, 5, 6, 7, 8}, r;
    v8i x = {1, 2, 3, 4, 5, 6, 7, 8};
    v16i y = {0}, z;
    v32i p = {0}, q = {0}, s;
    long long sum = 0;
    twice(&a, &r);
    for (int i = 0; i < 8; i++)
        sum = sum * 3 + r[i];
    x = add8(x, x);
    for (int i = 0; i < 16; i++)
        y[i] = i * 7;
    z = add16(y, 3, y);
    for (int i = 0; i < 32; i++)
        p[i] = i * i, q[i] = i;
    s = add32(p, q);
    for (int i = 0; i < 8; i++)
        sum = sum * 5 + x[i];
    for (int i = 0; i < 16; i++)
        sum = sum * 7 + z[i];
    for (int i = 0; i < 32; i++)
        sum = sum * 11 + s[i];
    printf("%lld\n", sum);
    return 0;
}
