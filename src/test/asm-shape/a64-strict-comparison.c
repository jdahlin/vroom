/* #1998: where the program reads the floating-point exceptions, `<` is the
 * comparison that raises "invalid" for a quiet NaN; isless is not.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -ffp-model=strict
 * MATCH: less: 0x1e612010|fcmpe
 * MATCH: lessf: 0x1e212010|fcmpe
 * MATCH: quiet: 0x1e612000|fcmp\t
 */
int less(double x, double y)
{
	return x < y;
}

int lessf(float x, float y)
{
	return x < y;
}

int quiet(double x, double y)
{
	return __builtin_isless(x, y);
}
