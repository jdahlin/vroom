/* Records and vectors through VIR's arm64 calls: empty C records (no register,
   no stack), homogeneous aggregates aligned to 32 bytes, 16-byte vectors and
   vector aggregates past v7 on the stack, and vector results of up to 4
   bytes (each lane widened in d0, one lane in s0, as clang). */
#include <stdio.h>

typedef struct {
} E;
struct __attribute__((aligned(32))) V {
	double a, b, c, d;
};
typedef float f4 __attribute__((vector_size(16)));
typedef unsigned char v4qi __attribute__((vector_size(4)));
typedef unsigned short v2hi __attribute__((vector_size(4)));
typedef unsigned char v2qi __attribute__((vector_size(2)));
typedef int v1si __attribute__((vector_size(4)));
struct F2 {
	f4 x, y;
};

__attribute__((noinline)) static E empty(int *n)
{
	E e;
	++*n;
	return e;
}
__attribute__((noinline)) static int around(int a, E e, int b, E f, int c)
{
	return a * 100 + b * 10 + c;
}
__attribute__((noinline)) static double vsum(struct V v, double k)
{
	return v.a + v.b * 2 + v.c * 3 + v.d * 4 + k;
}
__attribute__((noinline)) static struct V vmake(double x)
{
	struct V v = {x, x + 1, x + 2, x + 3};
	return v;
}
__attribute__((noinline)) static f4 nine(f4 a, f4 b, f4 c, f4 d, f4 e, f4 f,
					f4 g, f4 h, f4 i)
{
	return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 +
	       i * 9;
}
__attribute__((noinline)) static float pairs(struct F2 a, struct F2 b,
					     struct F2 c, struct F2 d,
					     struct F2 e)
{
	return a.x[0] + b.y[1] + c.x[2] + d.y[3] + e.x[0] * 10 + e.y[3] * 100;
}
__attribute__((noinline)) static v4qi dbl4(v4qi v) { return v + v; }
__attribute__((noinline)) static v2hi dbl2h(v2hi v) { return v + v; }
__attribute__((noinline)) static v2qi dbl2(v2qi v) { return v + v; }
__attribute__((noinline)) static v1si dbl1(v1si v) { return v + v; }

int main(void)
{
	int n = 0;
	E e = empty(&n);
	printf("%d %d\n", n, around(1, e, 2, empty(&n), 3));
	printf("%g\n", vsum(vmake(1.5), 0.25));
	f4 a = {1, 2, 3, 4};
	f4 r = nine(a, a, a, a, a, a, a, a, a + 1);
	printf("%g %g %g %g\n", r[0], r[1], r[2], r[3]);
	struct F2 p = {{1, 2, 3, 4}, {5, 6, 7, 8}};
	printf("%g\n", pairs(p, p, p, p, p));
	v4qi q = dbl4((v4qi){1, 2, 3, 200});
	v2hi h = dbl2h((v2hi){7, 40000});
	v2qi s = dbl2((v2qi){9, 130});
	v1si o = dbl1((v1si){-21});
	printf("%d %d %d %d %d %d %d %d %d\n", q[0], q[1], q[2], q[3], h[0],
	       h[1], s[0], s[1], o[0]);
	return 0;
}
