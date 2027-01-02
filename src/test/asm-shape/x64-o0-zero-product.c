/* -O0: a product folded to 0 leaves nothing behind: the loads that fed it go (they are not
 * volatile), and the sum it was added to is the other operand (no leal (%rcx), %ecx).
 *
 * Why: llvm-test-suite Misc himenobmtxpa, whose MR(mt,0,i,j,k) multiplies 0 by three fields
 * (1.16 of clang's instructions at -O0).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: at: [\t]12\(%r
 * NO-TEXT: at: \tleal\t\(%r[a-z]+\), %e
 */
struct Mat {
    float *m;
    int mnums, mrows, mcols, mdeps;
};

float at(struct Mat *a, int i, int j, int k)
{
    return a->m[0 * a->mrows * a->mcols * a->mdeps + i * a->mcols * a->mdeps +
                j * a->mdeps + k];
}
