/* -O0: a variable's increment is a load, add and store, as clang, not addl $1 on its frame
 * slot: the slot is read again right after, and on recent x86 cores a plain store forwards to
 * that read nearly for free where a read-modify-write's store does not.  Memory reached
 * through a pointer keeps the one instruction (zlib's s->strstart++).
 *
 * Why: llvm-test-suite Misc matmul_f64_4x4: its copy loop's addl $1, -156(%rbp) made the
 * program 1.3x clang's cycles with the same instructions; expanded, 0.74x of before.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: copy: \taddl\t\$1, -\d+\(%rbp\)
 * TEXT: bump: \taddl\t\$1, \(%r[a-z]x\)
 */
void copy(double *out, const double *in)
{
    for (unsigned n = 0; n < 16; ++n)
        out[n] = in[n];
}

struct state {
    unsigned start;
};
void bump(struct state *s) { s->start++; }
