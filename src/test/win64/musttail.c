/* musttail on Windows x64 through VIR (-O2), as clang: arguments in registers, stack arguments
   written to the caller's own incoming words (a parameter swap among them), an indirect callee,
   mutual recursion deep enough that real calls would overflow the stack.  (The direct emitter
   refuses musttail under the Microsoft convention.) */
#include <stdio.h>
#define TAIL __attribute__((musttail))
typedef struct op { long long (*fn)(const struct op *, long long, long long, long long, double); } op;
static long long fin(const op *p, long long n, long long a, long long b, double x) { (void)p; return n * 1000000 + a * 1000 + b + (long long)x; }
static long long swap(const op *p, long long n, long long a, long long b, double x)
{
	volatile char pad[200];
	pad[n & 127] = 1;
	if (!n)
		TAIL return p[1].fn(p, n, a, b, x);
	TAIL return p->fn(p, n - pad[n & 127], b, a, x + 1.0);
}
static long long busy(long long n, long long a, long long b, long long c, long long d, long long e)
{
	if (!n) return a + 2 * b + 3 * c + 4 * d + 5 * e;
	TAIL return busy(n - 1, e, d, c, b, a + 1);
}
static int is_odd(unsigned n);
static int is_even(unsigned n) { if (!n) return 1; TAIL return is_odd(n - 1); }
static int is_odd(unsigned n) { if (!n) return 0; TAIL return is_even(n - 1); }
int main(void)
{
	op prog[2] = {{swap}, {fin}};
	printf("%lld %lld %d\n", swap(prog, 5, 1, 2, 0.5), busy(1000001, 1, 2, 3, 4, 5), is_even(10000001));
	return 0;
}
