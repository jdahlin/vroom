/* flags: -std=gnu23 */
/* __warn_memset_zero_len (nothing), __builtin_align_up, _align_down, _is_aligned, _launder, _clear_padding and _alloca_with_align */
typedef __UINTPTR_TYPE__ uptr;
void *memset(void *, int, __SIZE_TYPE__);

_Alignas(64) static char buffer[128];
static char *up = __builtin_align_up(&buffer[3], 8);
static char *down = __builtin_align_down(&buffer[35], 16);
_Static_assert(__builtin_align_up(5u, 4) == 8, "");
_Static_assert(__builtin_align_up((signed char)-3, 4) == 0, "");
_Static_assert(__builtin_align_up((unsigned char)3, 128) == 128, "");
_Static_assert(__builtin_align_down(-1, 16) == -16, "");
_Static_assert(__builtin_align_down((__int128)1 << 90 | 5, 8) == (__int128)1 << 90, "");
_Static_assert(!__builtin_is_aligned(6, 4), "");
_Static_assert(_Generic(__builtin_align_up((const char *)0, 8), const char *: 1), "");
_Static_assert(_Generic(__builtin_align_up((short)1, 8), short: 1), "");

__attribute__((noinline)) static int align(char *p, long n, unsigned by)
{
	uptr u = (uptr)p, m = by - 1;
	return (uptr)__builtin_align_up(p, by) != ((u + m) & ~m) ||
	       (uptr)__builtin_align_down(p, by) != (u & ~m) ||
	       __builtin_is_aligned(p, by) != !(u & m) ||
	       __builtin_align_up(n, by) != ((n + (long)m) & ~(long)m) ||
	       __builtin_align_down(n, by) != (n & ~(long)m);
}

__attribute__((noinline)) static int blocks(unsigned long n)
{
	char *a = __builtin_alloca_with_align(n, 1024);
	char *b = __builtin_alloca_with_align_uninitialized(24, 512);
	char *c = __builtin_alloca_with_align(n, 8);
	int i, bad = ((uptr)a & 127) || ((uptr)b & 63);
	memset(a, 1, n), memset(b, 2, 24), memset(c, 3, n);
	for (i = 0; i < n; i++)
		bad |= a[i] != 1 || c[i] != 3;
	for (i = 0; i < 24; i++)
		bad |= b[i] != 2;
	return bad;
}

struct Inner { signed char c; short s; };
struct Padded {
	signed char c;
	int i;
	unsigned a : 3, : 2, b : 5;
	struct Inner inner[2];
	union { char c; int i; } u;
	union { char c; short s; } v;
	long long l;
	signed char end;
};

__attribute__((noinline)) static int padding(void)
{
	struct Padded x;
	unsigned char *b = (unsigned char *)&x;
	unsigned long i, held = 0;
	memset(&x, 0xff, sizeof x);
	__builtin_clear_padding(&x);
	for (i = 0; i < sizeof x; i++)
		held += __builtin_popcount(b[i]);
	if (x.c != -1 || x.i != -1 || x.a != 7 || x.b != 31 || x.l != -1 ||
	    x.inner[1].c != -1 || x.inner[1].s != -1 || x.u.i != -1 ||
	    x.end != -1)
		return 1;
	return held != 8 + 32 + 8 + 2 * 24 + 32 + 16 + 64 + 8;
}

/* an object's bits that no value of its type has */
typedef float Three __attribute__((ext_vector_type(3)));
typedef _Bool Bits __attribute__((ext_vector_type(5)));
struct Unused {
	_BitInt(37) b;
	char c;
	Three v;
	Bits m;
	_BitInt(65) wide;
	_Complex long double z;
};
__attribute__((noinline)) static int unused(void)
{
	struct Unused x;
	unsigned char *b = (unsigned char *)&x;
	unsigned long i, held = 0, real = 8 * sizeof(long double);
	if (__LDBL_MANT_DIG__ == 64)
		real = 80;
	memset(&x, 0xff, sizeof x);
	__builtin_clear_padding(&x);
	for (i = 0; i < sizeof x; i++)
		held += __builtin_popcount(b[i]);
	return b[4] != 31 || b[5] || b[8] != 0xff || b[9] || b[27] != 0xff ||
	       b[28] || held != 37 + 8 + 96 + 5 + 65 + real * 2;
}

int main(void)
{
	int i, n = 3, *p = &n;
	__warn_memset_zero_len();
	if (up != buffer + 8 || down != buffer + 32)
		return 1;
	for (i = 0; i < 40; i++)
		if (align(buffer + i, i * 7 - 90, 1u << i % 7) || blocks(i + 1))
			return 2;
	if (padding())
		return 3;
	if (unused())
		return 5;
	char *q = buffer + 1;
	if (__builtin_align_up(q++, 4) != buffer + 4 || q != buffer + 2)
		return 4;
	return *__builtin_launder(p) != 3;
}
