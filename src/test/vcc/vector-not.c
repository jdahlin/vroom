/* ~ of integer vectors, 16 bytes and 32 (VIR: xor with all ones) */
int printf(const char *, ...);
typedef int I4 __attribute__((vector_size(16)));
typedef unsigned char U16 __attribute__((vector_size(16)));
typedef short S16 __attribute__((vector_size(32)));
static volatile int zero;
__attribute__((noinline)) static I4 ni(I4 a) { return ~a; }
__attribute__((noinline)) static U16 nc(U16 a) { return ~a; }
__attribute__((noinline)) static void ns(S16 *r, S16 *a) { *r = ~*a; }
int main(void) {
    I4 a = {1 + zero, -1, 0, 100}; U16 b = {0, 1, 2, 255}; S16 c = {1 + zero, 2, -3}, d;
    I4 x = ni(a); U16 y = nc(b); ns(&d, &c); int bad = 0;
    for (int i = 0; i < 4; i++) bad += x[i] != ~a[i];
    for (int i = 0; i < 16; i++) bad += y[i] != (unsigned char)~b[i];
    for (int i = 0; i < 16; i++) bad += d[i] != (short)~c[i];
    printf("%d wrong lanes\n", bad);
    return bad != 0;
}
