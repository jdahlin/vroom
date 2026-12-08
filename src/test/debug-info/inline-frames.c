/* inline-frames: at -O2 each inlined call is a DW_TAG_inlined_subroutine
 * under its caller, named by an abstract entry, at the callee's name on the
 * call's line, as clang's (a profiler's stack of a sample in it). */
static inline int inner(int x)
{
	return x * x + 7;
}

static inline int outer(int x)
{
	int y = inner(x + 1);
	return y ^ (x << 3);
}

int entry(int a, int b)
{
	int s = outer(a);
	s += outer(b) * 5;
	return s;
}
