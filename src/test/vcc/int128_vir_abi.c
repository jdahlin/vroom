/* __int128 through VIR on arm64: arguments at odd register positions (the
   even-pair rule) and on the stack, results in x0:x1, carries, mul, div/mod,
   variable shifts, compares, float conversions. */
typedef unsigned __int128 U;
typedef __int128 S;

__attribute__((noinline)) static U odd(int a, U b, int c, U d)
{
	return b + d + (U)(a + c);
}
__attribute__((noinline)) static S stacked(long a, long b, long c, long d,
					   long e, long f, long g, S x, S y)
{
	return x - y + a + b + c + d + e + f + g;
}
__attribute__((noinline)) static U addc(U a, U b) { return a + b; }
__attribute__((noinline)) static U subc(U a, U b) { return a - b; }
__attribute__((noinline)) static U mul(U a, U b) { return a * b; }
__attribute__((noinline)) static S sdiv(S a, S b) { return a / b; }
__attribute__((noinline)) static S smod(S a, S b) { return a % b; }
__attribute__((noinline)) static U udiv(U a, U b) { return a / b; }
__attribute__((noinline)) static U umod(U a, U b) { return a % b; }
__attribute__((noinline)) static U shl(U a, int n) { return a << n; }
__attribute__((noinline)) static U lshr(U a, int n) { return a >> n; }
__attribute__((noinline)) static S ashr(S a, int n) { return a >> n; }
__attribute__((noinline)) static int lt(S a, S b) { return a < b; }
__attribute__((noinline)) static int ult(U a, U b) { return a < b; }
__attribute__((noinline)) static double tod(S a) { return (double)a; }
__attribute__((noinline)) static float tof(U a) { return (float)a; }
__attribute__((noinline)) static S fromd(double a) { return (S)a; }
__attribute__((noinline)) static U fromf(float a) { return (U)a; }

int main(void)
{
	U unit = (U)1 << 64;
	if (odd(1, unit + 5, 2, 3 * unit) != 4 * unit + 8) return 1;
	if (stacked(1, 2, 3, 4, 5, 6, 7, 10 * unit, unit) != 9 * unit + 28)
		return 2;
	if (addc(unit - 1, 1) != unit) return 3;
	if (subc(unit, 1) != unit - 1) return 4;
	if (mul(unit + 1, unit - 1) != (U)0 - 1) return 5;
	if (sdiv(-(S)(7 * unit), 2) != -(S)(7 * unit / 2)) return 6;
	if (smod(-(S)(7 * unit + 3), (S)unit) != -3) return 7;
	if (udiv(7 * unit + 3, unit) != 7) return 8;
	if (umod(7 * unit + 3, unit) != 3) return 9;
	for (int n = 0; n < 128; n++) {
		if (shl(1, n) != (U)1 << n) return 10;
		if (lshr((U)1 << 127, n) != ((U)1 << 127) >> n) return 11;
		if (ashr(-(S)unit, n) != (-(S)unit) >> n) return 12;
	}
	if (!lt(-1, 1) || lt(unit, 1)) return 13;
	if (ult((U)0 - 1, 1) || !ult(1, unit)) return 14;
	if (tod(-(S)unit) != -18446744073709551616.0) return 15;
	if (tof(unit) != 18446744073709551616.0f) return 16;
	if (fromd(-18446744073709551616.0) != -(S)unit) return 17;
	if (fromf(18446744073709551616.0f * 4) != 4 * unit) return 18;
	return 0;
}
