/* clang's two-argument __builtin_shufflevector: the mask is a vector, indices mod the lanes */
int printf(const char *, ...);
typedef unsigned short v8 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));
typedef int i4 __attribute__((vector_size(16)));

__attribute__((noinline)) static v8 pick(v8 a, v8 m) { return __builtin_shufflevector(a, m); }
__attribute__((noinline)) static f4 pickf(f4 a, i4 m) { return __builtin_shufflevector(a, m); }

int main(void)
{
	v8 a = { 10, 11, 12, 13, 14, 15, 16, 17 };
	v8 m = { 1, 1, 3, 3, 7, 6, 8, 65535 };
	v8 r = pick(a, m);
	f4 f = { 0.5f, 1.5f, 2.5f, 3.5f };
	i4 n = { 3, -1, 4, 1 };
	f4 g = pickf(f, n);

	for (int i = 0; i < 8; i++)
		printf("%d ", r[i]);
	for (int i = 0; i < 4; i++)
		printf("%g ", g[i]);
	printf("\n");
	return !(r[0] == 11 && r[4] == 17 && r[6] == 10 && r[7] == 17 && g[1] == 3.5f && g[2] == 0.5f);
}
