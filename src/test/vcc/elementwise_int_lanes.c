/* clang's integer elementwise builtins and reduce_mul on 16-byte vectors (x86-64: lane by lane) */
#if defined(__x86_64__)
#include <stdio.h>
typedef int v4 __attribute__((vector_size(16)));
typedef unsigned char v16 __attribute__((vector_size(16)));
typedef long long v2 __attribute__((vector_size(16)));
__attribute__((noinline)) void p(const char *s, v4 x) { printf("%s %d %d %d %d\n", s, x[0], x[1], x[2], x[3]); }
int main(void)
{
    v4 a = {0, 1, -1, 0x12345678}, b = {7, -3, 99, 5}, c = {0, 1, 33, -2};
    p("pop", __builtin_elementwise_popcount(a));
    p("rev", __builtin_elementwise_bitreverse(a));
    p("clz", __builtin_elementwise_clzg(a, b));
    p("ctz", __builtin_elementwise_ctzg(a, b));
    p("fshl", __builtin_elementwise_fshl(a, b, c));
    p("fshr", __builtin_elementwise_fshr(a, b, c));
    printf("mul %d\n", __builtin_reduce_mul(b));
    v16 q = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 255};
    v16 r = __builtin_elementwise_bitreverse(q);
    printf("b %d %d %d\n", r[0], r[15], __builtin_reduce_mul(q));
    v2 l = {3, -5};
    printf("l %lld %lld\n", __builtin_reduce_mul(l), __builtin_elementwise_popcount(l)[1]);
    return 0;
}
#else
int main(void) { return 0; }
#endif
