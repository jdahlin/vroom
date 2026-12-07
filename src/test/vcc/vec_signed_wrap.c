/* A 64-bit signed loop whose bounds make n - u wrap: from INT64_MAX - 7 while i < INT64_MIN + 8
   it runs no iteration, and the vector loop must not either (CodeRabbit on PR 1048). */
#include <stdint.h>
#include <stdio.h>

static int out[64];

__attribute__((noinline)) static void fill(int *p, int64_t s, int64_t n)
{
	for (int64_t i = s; i < n; i++)
		p[i - s] = 7;
}

int main(void)
{
	unsigned h = 0;

	fill(out, INT64_MAX - 7, INT64_MIN + 8);
	fill(out + 32, 0, 16);
	fill(out + 50, INT64_MIN, INT64_MIN + 9);
	for (int k = 0; k < 64; k++)
		h = h * 31 + (unsigned)out[k];
	printf("%x\n", h);
	return 0;
}
