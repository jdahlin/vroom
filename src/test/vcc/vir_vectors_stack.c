/* 16-byte vectors past the eight vector registers: on the stack, 16-aligned
   (arm64: after v7; x86-64 System V: after xmm7), mixed with doubles,
   integers and a homogeneous aggregate. */
#include <stdio.h>

typedef int i4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));

__attribute__((noinline)) static int ten(i4 a, i4 b, i4 c, i4 d, i4 e, i4 f,
					 i4 g, i4 h, i4 i, i4 j)
{
	i4 s = a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 +
	       i * 9 + j * 10;
	return s[0] + s[1] * 3 + s[2] * 5 + s[3] * 7;
}
__attribute__((noinline)) static double mixed(double x, d2 a, int n, d2 b,
					      d2 c, d2 d, double y, d2 e,
					      d2 f, d2 g, long m, d2 h, d2 i)
{
	d2 s = a + b + c * 2 + d + e * 3 + f + g + h * 4 + i * 5;
	return s[0] + s[1] * 10 + x + y * 2 + n + m * 3;
}
__attribute__((noinline)) static i4 back(i4 a, i4 b, i4 c, i4 d, i4 e, i4 f,
					 i4 g, i4 h, i4 i)
{
	return i - a + h;
}

int main(void)
{
	i4 v[10];
	for (int k = 0; k < 10; k++)
		v[k] = (i4){k, k + 1, k * 2, -k};
	printf("%d\n", ten(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7],
			   v[8], v[9]));
	d2 a = {1.5, 2.5}, b = {-1, 4};
	printf("%g\n", mixed(0.5, a, 3, b, a, b, 7.25, a, b, a, 11, b, a));
	i4 r = back(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[9]);
	printf("%d %d %d %d\n", r[0], r[1], r[2], r[3]);
	return 0;
}
