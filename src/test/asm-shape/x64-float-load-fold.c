/* A scalar float read once by the arithmetic after it is that instruction's memory operand
 * (addss (mem), %xmm), as clang's: no movss of its own.  Either operand of an addition, the second
 * of a subtraction.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: sum: addss\t[0-9]*\(%r
 * NO-TEXT: sum: movss\t[0-9]*\(%rsi
 * TEXT: diff: subsd\t[0-9]*\(%r
 */
float sum(const float *a, const float *b)
{
	float x = *a;
	return x + *b;
}

double diff(double x, const double *b)
{
	return x - *b;
}
