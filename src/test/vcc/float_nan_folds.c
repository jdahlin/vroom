/*% xfail when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* A conversion quiets a NaN and keeps the part of its payload that fits, also
   when it folds, as the targets' instructions do ([IEEE 754] 6.2.3) */
#define BITS(type, value) __builtin_bit_cast(type, value)
typedef unsigned short U16;
typedef unsigned long long U64;

static const U64 folded[] = {
	BITS(unsigned, (float)__builtin_nan("0x123456789abcd")),
	BITS(unsigned, (float)__builtin_nans("0x123456789abcd")),
	BITS(U64, (double)__builtin_nanf("0x1234")),
	BITS(U64, (double)__builtin_nansf("0x1234")),
	BITS(U64, (double)(float)-__builtin_nan("0x123456789abcd")),
	BITS(U16, (_Float16)__builtin_nan("0x123456789abcd")),
	BITS(U64, (double)(_Float16)__builtin_nan("0x123456789abcd")),
};
static const U64 expected[] = {
	0x7fc91a2b, 0x7fc91a2b, 0x7ff8024680000000, 0x7ff8024680000000, 0xfff9234560000000, 0x7e48, 0x7ff9200000000000,
};

int main(void)
{
	volatile U64 payload = 0x7ff923456789abcd;

	for (int i = 0; i < 7; i++)
		if (folded[i] != expected[i])
			return i + 1;
	return BITS(unsigned, (float)BITS(double, payload)) == expected[0] ? 0 : 8;
}
