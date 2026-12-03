/* _BitInt of every size class through VIR: up to 64 bits (one register),
   65..128 (two words), over 128 (x86-64 only: clang refuses them on arm64;
   in memory as clang): arithmetic, wrap, compares, conversions, arguments
   and results. */
#include <stdio.h>

typedef _BitInt(7) s7;
typedef unsigned _BitInt(37) u37;
typedef _BitInt(64) s64;
typedef unsigned _BitInt(100) u100;
__attribute__((noinline)) static s7 add7(s7 a, s7 b) { return a + b; }
__attribute__((noinline)) static u37 mul37(u37 a, u37 b) { return a * b; }
__attribute__((noinline)) static s64 neg64(s64 a) { return -a; }
__attribute__((noinline)) static u100 shl100(u100 a, int n) { return a << n; }

#ifdef __x86_64__
typedef _BitInt(200) s200;
typedef unsigned _BitInt(256) u256;

__attribute__((noinline)) static s200 add200(s200 a, s200 b, int c)
{
	return a + b + c;
}
__attribute__((noinline)) static s200 mul200(s200 a, long b)
{
	return a * b;
}
__attribute__((noinline)) static int cmp200(s200 a, s200 b)
{
	return (a < b) * 2 + (a == b);
}
__attribute__((noinline)) static u256 not256(u256 a) { return ~a ^ 5; }
__attribute__((noinline)) static double tod(s200 a) { return (double)a; }
__attribute__((noinline)) static long tol(u256 a) { return (long)a; }
#endif

static void hex(const char *name, const void *p, int bytes)
{
	const unsigned char *b = p;
	printf("%s ", name);
	for (int k = bytes; k-- > 0;)
		printf("%02x", b[k]);
	printf("\n");
}

int main(void)
{
	printf("%d\n", (int)add7(60, 10));
	printf("%llu\n", (unsigned long long)mul37(123456789, 3000));
	printf("%lld\n", (long long)neg64(-5));
	u100 s = shl100(3, 97);
	printf("%llx %llx\n", (unsigned long long)(s >> 64),
	       (unsigned long long)s);
#ifdef __x86_64__
	s200 a = ((s200)1 << 150) + 12345, b = -((s200)7 << 120);
	s200 r = add200(a, b, -3);
	hex("add", &r, 25);
	r = mul200(a, -9);
	hex("mul", &r, 25);
	printf("%d %d %d\n", cmp200(a, b), cmp200(b, a), cmp200(a, a));
	u256 n = not256((u256)1 << 200);
	hex("not", &n, 32);
	printf("%ld\n", tol(n));
	(void)tod;
#endif
	return 0;
}
