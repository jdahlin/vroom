/* -O0: a field of an indexed element (z[i].ip) is one operand 4(base,index,8), as clang, not a
 * leaq of the element first; and a leaf with no locals ends without movq %rbp, %rsp (rsp is
 * rbp already).
 *
 * Why: llvm-test-suite Stanford Oscar (Fft's z[i].ip and w[j].ip; Rand, called per element).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: field: \tmovss\t4\(%r[a-z]+,%r[a-z]+,8\), %xmm0
 * NO-TEXT: field: \tleaq\t
 * NO-TEXT: rand_next: \tmovq\t%rbp, %rsp
 */
struct complex {
    float rp, ip;
};

float field(struct complex *z, int i) { return z[i].ip; }

long seed;
int rand_next(void)
{
    seed = (seed * 1309L + 13849L) & 65535L;
    return (int)seed;
}
