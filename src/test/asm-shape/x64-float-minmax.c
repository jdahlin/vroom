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
 *
 * The second operand is read from memory, and nothing goes through a spare register: VIR has one
 * operation for it (fmin, fmax: vir/pass/float-extremes.cpp), where the compare and the select
 * both read each value.  Why: SkRTree's search intersects two rectangles by four of these for
 * each child, 24 instructions for clang's 8 (rtree_*_query, 2.4 to 5.5 times its time).
 * MATCH: overlap: maxss\s+0?\(%rsi\)
 * MATCH: overlap: minss\s+4\(%rsi\)
 * NO-MATCH: overlap: xmm14|movaps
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

int overlap(const float *a, const float *b)
{
	float low = a[0] > b[0] ? a[0] : b[0];
	float high = a[1] < b[1] ? a[1] : b[1];

	return low < high;
}
