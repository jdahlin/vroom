/* A value that both ways to a call make for its argument is made in the argument's register: the block parameter that
 * joins them is hinted to it, and what is passed to the parameter follows that hint.
 *
 * Why: each way made it in %rax and the join moved it, 1,000 moves in ten files of V8.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: pick: leaq\t\(%r[a-z]+,%r[a-z]+,4\), %rdi
 * NO-MATCH: pick: movq\t%rax, %rdi
 */
void use(long, int);
extern "C" void pick(int c, long *p, int k)
{
    long v;
    if (c)
        v = *p + 3;
    else
        v = p[1] * 5;
    use(v, k);
}
