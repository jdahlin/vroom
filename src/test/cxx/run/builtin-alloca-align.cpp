/* [impl.clang] __builtin_alloca_with_align, its alignment in bits, and the uninitialized forms */
extern "C" void *memset(void *, int, __SIZE_TYPE__);

template<int Bits>
__attribute__((noinline)) static bool blocks(unsigned long n)
{
	char *a = static_cast<char *>(__builtin_alloca_with_align(n, 1024));
	char *b = static_cast<char *>(__builtin_alloca_with_align_uninitialized(24, Bits));
	char *c = static_cast<char *>(__builtin_alloca_with_align(n, 8));
	char *d = static_cast<char *>(__builtin_alloca_uninitialized(n));
	bool good = __builtin_is_aligned(a, 128) && __builtin_is_aligned(b, Bits / 8);
	memset(a, 1, n);
	memset(b, 2, 24);
	memset(c, 3, n);
	memset(d, 4, n);
	for (unsigned long i = 0; i < n; i++)
		good = good && a[i] == 1 && c[i] == 3 && d[i] == 4;
	for (int i = 0; i < 24; i++)
		good = good && b[i] == 2;
	return good;
}

int main()
{
	for (unsigned long n = 1; n < 40; n++)
		if (!blocks<512>(n) || !blocks<2048>(n))
			return 1;
}
