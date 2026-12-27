/* abs, labs and llabs in C++ are computed, not called.
 *
 * Why: the C++ front end leaves __builtin_abs, and with it std::abs, a call of the library's
 * function (math-calls computes it, as it does fabs); clang calls none.
 *
 * TARGET: x86_64-linux-gnu
 * NO-MATCH: of_int: abs@PLT
 * NO-MATCH: of_long: abs@PLT
 * NO-MATCH: of_long_long: abs@PLT
 * MATCH: of_int: \tcmov
 */
extern "C" int abs(int) noexcept;
extern "C" int of_int(int x)
{
	return __builtin_abs(x) + abs(x + 1);
}
extern "C" long of_long(long x)
{
	return __builtin_labs(x);
}
extern "C" long long of_long_long(long long x)
{
	return __builtin_llabs(x);
}
