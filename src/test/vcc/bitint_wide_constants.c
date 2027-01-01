//% flags -std=c23
//% xfail when=os:emscripten why=WebAssembly has no _BitInt of more than 128 bits (clang refuses it)
/* Constants of more than 128 bits: each folded value against the same operation at run time. */
typedef signed _BitInt(200) S;
typedef unsigned _BitInt(300) U;
#define M ((S)1 << 197)
#define N 0x123456789abcdef0123456789abcdef0123456789abcdefuwb
static const S folded[] = {
	-M / 7, -M % 7, M / -12345678901234567890123wb, (M + 12345) % -99999999999999999999999wb,
	-M >> 77, M >> 5 ^ 0x5555, ~M | 0xff, -M & 0xffffffffffffffffffffffffffwb, M - 1, M * -3,
};
static const U wrapped[] = {(U)N * 98765432109876543210uwb * N, (U)0 - N, (U)N << 250, ~(U)N, -(U)1 / N};
static const double rounded[] = {
	M + 1, -M, 0x1000000000000080000000000000000000000000001uwb, 0x1000000000000080000000000000000000000000000uwb,
};
static const float narrow[] = {(U)0xffffff8 << 90, (U)0xffffff7 << 90, (U)1 << 127, (U)1 << 128};
static const S truncated[] = {(S)0x1.8p150, (S)-0x1.23456789abcdep180, (S)-0.75};
static const int compared[] = {M > -M, M == M + 1, -M < 1 - M, !M, (_Bool)M, (int)(M + 5)};

int main(void)
{
	volatile S m = M, seven = 7, a = -12345678901234567890123wb, b = -99999999999999999999999wb;
	volatile U n = N, one = 1;
	const S s[] = {-m / seven, -m % seven, m / a, (m + 12345) % b,
	               -m >> 77, m >> 5 ^ 0x5555, ~m | 0xff, -m & 0xffffffffffffffffffffffffffwb, m - 1, m * -3};
	const U u[] = {n * 98765432109876543210uwb * n, 0 - n, n << 250, ~n, -one / n};
	volatile double d150 = 0x1.8p150, d180 = -0x1.23456789abcdep180, d0 = -0.75;
	const S t[] = {(S)d150, (S)d180, (S)d0};

	for (int i = 0; i < 10; i++)
		if (s[i] != folded[i])
			return 1 + i;
	for (int i = 0; i < 5; i++)
		if (u[i] != wrapped[i])
			return 20 + i;
	for (int i = 0; i < 3; i++)
		if (t[i] != truncated[i])
			return 30 + i;
	if (rounded[0] != 0x1p197 || rounded[1] != -0x1p197)
		return 40;
	/* above and at the middle of two doubles: up, and to the even one */
	if (rounded[2] != 0x1.0000000000001p168 || rounded[3] != 0x1p168)
		return 41;
	if (narrow[0] != 0x1p118f || narrow[1] != 0xffffffp94f || narrow[2] != 0x1p127f || narrow[3] != __builtin_inff())
		return 42;
	const int expected[] = {1, 0, 1, 0, 1, 5};
	for (int i = 0; i < 6; i++)
		if (compared[i] != expected[i])
			return 50 + i;
	return 0;
}
