/* `a > b ? a : b` is maxss and `a < b ? a : b` minss (clang's): a strict compare whose select
 * returns one of the compared values, whose second source is the result when the operands are
 * unordered or equal, as the select's.  No compare, no setcc, no branch.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: biggest: maxss
 * NO-TEXT: biggest: ucomiss
 * TEXT: smallest: minsd
 * NO-TEXT: smallest: j[a-z]+\t
 * TEXT: reversed: minss
 */
float biggest(float a, float b)
{
	return a > b ? a : b;
}

double smallest(double a, double b)
{
	return a < b ? a : b;
}

float reversed(float a, float b)
{
	return a > b ? b : a;
}
