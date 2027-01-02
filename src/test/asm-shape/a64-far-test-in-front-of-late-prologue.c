/* A test of a bit whose label may be too far becomes two instructions, which moves the place of a prologue that is not at the
 * function's start: it stood in the middle of the way that needs no frame, and a label was gone (Linux's assign_work).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-asynchronous-unwind-tables -fno-unwind-tables
 * MATCH: early: \ttbn?z(.*\n)*\tret\n\.LBB\w+:\n\tstp\tx29, x30
 */
void slow(long *);
long early(long *p, long x)
{
	if (__builtin_expect(x == 77, 0)) {
		__asm__ volatile(".pushsection .data.far,\"aw\"\n\t.long 1\n\t.popsection\n\tnop" ::: "memory");
		slow(p);
		return p[1] + 1;
	}
	if (x & 8)
		p[2] = x;
	if (x & 32)
		p[3] = x;
	return 5;
}
