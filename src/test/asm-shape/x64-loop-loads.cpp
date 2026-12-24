/* A `for` loop that adds up in memory or multiplies by a field.
 *
 * Why: the loop's test was in front, so a load of its body could not leave it (the body may not run),
 * and a sum in memory was loaded again each round, behind the store of the round before: that
 * load waits for the store, which takes longer than the addition.  In registers the sum also changed
 * places each round, by a move and a jump, when the loop's exit read it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: blur: addss	%xmm[0-9]+, (%xmm[0-9]+)\n	movss	\1,
 * WITHOUT: blur: jmp
 * MATCH: field: addss	%xmm[0-9]+, %xmm[0-9]+\n	leaq	[^\n]*\n	cmpq	[^\n]*\n	jl	
 * NO-MATCH: field: mulss\t4\(%rdi\)
 */
struct S {
    int n;
    float k;
};
extern "C" {
void blur(float *sum, const unsigned char *in, const float *w, int m)
{
    for (int i = 0; i < m; i++)
        *sum += in[i] * w[i];
}
float field(const S *s, const float *a)
{
    float t = 0;
    for (int i = 0; i < s->n; i++)
        t += a[i] * s->k;
    return t;
}
}
