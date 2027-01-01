/* flags: -std=gnu23 */
/* __builtin_stdc_*, __builtin_bitreverseg and __builtin_bswapg of every width, constant and not, against a loop over the bits */
typedef unsigned __int128 u128;

#define WIDTH(T) ((int)__builtin_popcountg((T)-1))

#define CHECK(T, NAME)                                                         \
	__attribute__((noinline)) static int NAME(T x)                         \
	{                                                                      \
		int n = WIDTH(T), ones = 0, lead0 = n, lead1 = 0, trail0 = n,  \
		    trail1 = 0, i;                                             \
		T reversed = 0, one = 1;                                       \
		for (i = 0; i < n; i++)                                        \
			if (x >> i & 1) {                                      \
				ones++, lead0 = n - 1 - i;                     \
				if (trail0 == n)                               \
					trail0 = i;                            \
				reversed |= (T)(one << (n - 1 - i));           \
			}                                                      \
		for (i = n - 1; i >= 0 && x >> i & 1; i--)                     \
			lead1++;                                               \
		for (i = 0; i < n && x >> i & 1; i++)                          \
			trail1++;                                              \
		T floor = x ? (T)(one << (n - 1 - lead0)) : 0;                 \
		T ceil = x == floor && x ? x : (T)((T)(floor << 1) | !x);      \
		if (__builtin_stdc_leading_zeros(x) != lead0) return 1;        \
		if (__builtin_stdc_leading_ones(x) != lead1) return 2;         \
		if (__builtin_stdc_trailing_zeros(x) != trail0) return 3;      \
		if (__builtin_stdc_trailing_ones(x) != trail1) return 4;       \
		if (__builtin_stdc_first_leading_zero(x) !=                    \
		    (lead1 == n ? 0 : lead1 + 1)) return 5;                    \
		if (__builtin_stdc_first_leading_one(x) !=                     \
		    (lead0 == n ? 0 : lead0 + 1)) return 6;                    \
		if (__builtin_stdc_first_trailing_zero(x) !=                   \
		    (trail1 == n ? 0 : trail1 + 1)) return 7;                  \
		if (__builtin_stdc_first_trailing_one(x) !=                    \
		    (trail0 == n ? 0 : trail0 + 1)) return 8;                  \
		if (__builtin_stdc_count_ones(x) != ones) return 9;            \
		if (__builtin_stdc_count_zeros(x) != n - ones) return 10;      \
		if (__builtin_stdc_has_single_bit(x) != (ones == 1)) return 11;\
		if (__builtin_stdc_bit_width(x) != n - lead0) return 12;       \
		if (__builtin_stdc_bit_floor(x) != floor) return 13;           \
		if (__builtin_stdc_bit_ceil(x) != ceil) return 14;             \
		if (__builtin_bitreverseg(x) != reversed) return 15;           \
		_Static_assert(_Generic(__builtin_stdc_bit_ceil(x), T: 1), "");\
		_Static_assert(_Generic(__builtin_stdc_bit_width(x),           \
					unsigned: 1), "");                     \
		return 0;                                                      \
	}

CHECK(unsigned char, u8)
CHECK(unsigned short, u16)
CHECK(unsigned, u32)
CHECK(unsigned long long, u64)
CHECK(u128, big)
CHECK(unsigned _BitInt(7), b7)
CHECK(unsigned _BitInt(37), b37)
CHECK(unsigned _BitInt(100), b100)
#if __BITINT_MAXWIDTH__ >= 200 /* (WebAssembly's are 128 bits at most) */
CHECK(unsigned _BitInt(200), b200)
#endif

#define SWAP(T, NAME)                                                          \
	__attribute__((noinline)) static int NAME(T x)                         \
	{                                                                      \
		int n = WIDTH(unsigned T), i;                                  \
		unsigned T u = x, swapped = 0;                                 \
		for (i = 0; i < n; i += 8)                                     \
			swapped |= (unsigned T)((unsigned T)(u >> i & 255)     \
						<< (n - 8 - i));               \
		return (unsigned T)__builtin_bswapg(x) != swapped ||           \
		       (unsigned T)__builtin_bswapg(u) != swapped;             \
	}
SWAP(char, s8)
SWAP(short, s16)
SWAP(int, s32)
SWAP(long long, s64)
SWAP(__int128, s128)
SWAP(_BitInt(48), s48)
SWAP(_BitInt(80), s80)
#if __BITINT_MAXWIDTH__ >= 200
SWAP(_BitInt(160), s160)
#endif

_Static_assert(__builtin_stdc_bit_ceil(5u) == 8, "");
_Static_assert(__builtin_stdc_bit_ceil((unsigned char)200) == 0, "");
_Static_assert(__builtin_stdc_bit_width(1u << 3) == 4, "");
_Static_assert(__builtin_stdc_bit_floor(0u) == 0, "");
_Static_assert(__builtin_stdc_leading_ones((unsigned short)0xf000) == 4, "");
_Static_assert(__builtin_stdc_first_leading_zero(~0u) == 0, "");
_Static_assert(__builtin_bswapg(0x11223344) == 0x44332211, "");
_Static_assert(__builtin_bswapg((u128)1) == (u128)1 << 120, "");
_Static_assert(__builtin_bitreverseg((unsigned char)1) == 128, "");
_Static_assert(__builtin_bitreverseg((signed char)1) == -128, "");

static int calls;
static unsigned next(void) { calls++; return 6; }

int main(void)
{
	unsigned long long v = 0;
	int i, bad = 0;
	for (i = 0; i < 200 && !bad; i++) {
		u128 w = (u128)v << 64 | ~v * 3;
		bad = u8(v) | u16(v) | u32(v) | u64(v) | big(w) | b7(v) |
		      b37(v) | b100(w);
		if (!bad)
			bad = (s8(v) | s16(v) | s32(v) | s64(v) | s128(w) |
			       s48(v) | s80(w)) << 5;
#if __BITINT_MAXWIDTH__ >= 200
		if (!bad)
			bad = b200((unsigned _BitInt(200))w << 70) | s160(w) << 5;
#endif
		if (i < 66)
			v = i < 64 ? 1ull << i : (i == 64 ? ~0ull : 0xff00ull);
		else
			v = v * 6364136223846793005ull + 1442695040888963407ull;
	}
	if (!bad && (__builtin_stdc_bit_ceil(next()) != 8 || calls != 1))
		bad = 99;
	return bad;
}
