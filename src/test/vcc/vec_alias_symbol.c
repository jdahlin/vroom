/* Two names of one array (the alias attribute): the vectorizer may not take two different
   symbols for different storage, so the store to A[i + 1] and the load of B[i] stay in order
   (CodeRabbit on PR 1048).  Lengths around the vector width. */
#include <stdio.h>

int A[64];
extern int B[64] __attribute__((alias("A")));

__attribute__((noinline)) static void shift_add(int n)
{
	for (int i = 0; i < n; i++)
		A[i + 1] = B[i] + 1;
}

int main(void)
{
	for (int n = 1; n < 40; n++) {
		unsigned s = 0;

		for (int i = 0; i < 64; i++)
			A[i] = i * 7;
		shift_add(n);
		for (int i = 0; i < 64; i++)
			s = s * 31 + (unsigned)A[i];
		printf("%d %x\n", n, s);
	}
	return 0;
}
