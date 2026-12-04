/* Stack arguments aligned to 32 and 64 bytes (x86-64 System V: a record in
   memory keeps its alignment, so the caller realigns its outgoing area as
   clang does); the callee sees them aligned and intact. */
#include <stdint.h>
#include <stdio.h>

struct __attribute__((aligned(32))) A32 {
	long a, b, c;
};
struct __attribute__((aligned(64))) A64 {
	long a[5];
};

__attribute__((noinline)) static long take32(int x, struct A32 s, int y)
{
	return s.a * 100 + s.b * 10 + s.c + x * y +
	       (long)((uintptr_t)&s % 32) * 1000000;
}
__attribute__((noinline)) static long take64(struct A64 s, long k,
					     struct A32 t)
{
	return s.a[0] + s.a[4] * 7 + k + t.c * 3 +
	       (long)((uintptr_t)&s % 64) * 1000000 +
	       (long)((uintptr_t)&t % 32) * 1000000;
}

int main(void)
{
	struct A32 s = {1, 2, 3};
	struct A64 b = {{5, 6, 7, 8, 9}};
	char pad[3] = {1, 2, 3};
	printf("%ld\n", take32(pad[0], s, pad[2]));
	printf("%ld\n", take64(b, 11, s));
	return 0;
}
