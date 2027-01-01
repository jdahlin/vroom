/* #1998: where the program reads the floating-point exceptions, `<` is the
 * comparison that raises "invalid" for a quiet NaN; isless is not.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -ffp-model=strict
 * MATCH: less: \tcomisd\t
 * MATCH: lessf: \tcomiss\t
 * MATCH: quiet: \tucomisd\t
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
