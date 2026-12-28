/* bit ? -x : x is the bit moved to the sign's place and xor'ed into x, in the vector registers.
 *
 * Why: Perlin noise picks its gradients' signs by the bits of a hash, which no predictor learns;
 * with a branch for each, the program spent 1.24 times clang's cycles.  And bits of a float that
 * are joined with others for a float (copysign) went through a general register and back, at three
 * cycles or more each way.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: negated: \tj\w+\t\.L
 * MATCH: negated: \tshlq\t\$63, (%\w+)\n\tmovq\t\1, (%xmm\d+)\n[\s\S]*pxor\t\2, %xmm0
 * NO-MATCH: sign_of: %xmm\d+, %[re]
 * MATCH: sign_of: \tpor\t%xmm1, %xmm0
 */
double negated(int h, double x)
{
	return (h & 1) == 0 ? x : -x;
}

double sign_of(double x, double y)
{
	return __builtin_copysign(x, y);
}
