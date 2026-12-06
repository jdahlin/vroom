/* a branch, a select and a stored comparison on `x & mask`, which x86-64 takes from the
   flags of the `and` */
#include <stdio.h>

static const unsigned long long values[] = {
	0, 1, 15, 16, 17, 64, 0x80, 0x80000000ull, 0xffffffffull, 0x100000000ull, 0x8000000000000000ull, ~0ull };
#define N (sizeof values / sizeof *values)

__attribute__((noinline)) static int branch32(unsigned x) { if (x & 16) return 5; return 9; }
__attribute__((noinline)) static int branch_high(unsigned x) { if (x & 0x80000000u) return 5; return 9; }
__attribute__((noinline)) static int branch64(unsigned long long x, unsigned long long m) { if (x & m) return 5; return 9; }
__attribute__((noinline)) static int equal(unsigned x) { return (x & 64) == 0; }
__attribute__((noinline)) static int different(unsigned x, unsigned m) { return (x & m) != 0; }
__attribute__((noinline)) static long choose(unsigned long long x, long a, long b) { return x & 0x80 ? a : b; }

int main(void)
{
	for (unsigned i = 0; i < N; i++)
		for (unsigned j = 0; j < N; j++) {
			unsigned long long x = values[i], m = values[j];
			printf("%d %d %d %d %d %ld\n", branch32((unsigned)x), branch_high((unsigned)x), branch64(x, m),
			       equal((unsigned)x), different((unsigned)x, (unsigned)m), choose(x, 3, 4));
		}
	return 0;
}
