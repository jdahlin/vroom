/*% xfail when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* A comparison builtin converts an integer operand to the other's type, also when it folds: one too large for the
   type is an infinity ([C23 6.3.1.8], F.3) */
static const int folded[] = {
	__builtin_islessgreater((_Float16)__builtin_inff(), 100000),
	__builtin_islessgreater(__builtin_inff(), ~(unsigned __int128)0),
	__builtin_isgreaterequal((_Float16)65504.0f, 100000),
	__builtin_isless((_Float16)65504.0f, 100000),
	__builtin_islessgreater(16777216.0f, 16777217),
	__builtin_islessgreater(16777216.0, 16777217),
};
static const int expected[] = {0, 0, 0, 1, 0, 1};

int main(void)
{
	volatile _Float16 half = __builtin_inff();
	volatile int large = 100000;

	for (int i = 0; i < 6; i++)
		if (folded[i] != expected[i])
			return i + 1;
	return __builtin_islessgreater(half, large) ? 7 : 0;
}
