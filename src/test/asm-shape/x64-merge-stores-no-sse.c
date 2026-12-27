/* Without SSE (the kernel's flags) merged stores are at most a general register wide.
 *
 * Why: merge-stores would else make vectors that the target has no register for, and the function
 * would be refused.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mno-sse
 * MATCH: zeros: movq\s+\$0, \(%rdi\)
 * MATCH: zeros: movq\s+\$0, 8\(%rdi\)
 * NO-MATCH: zeros: xmm|movl
 * NO-MATCH: copied: xmm
 */
struct S {
    int a, b, c, d;
};
void zeros(struct S *s)
{
    s->a = 0;
    s->b = 0;
    s->c = 0;
    s->d = 0;
}
void copied(struct S *s, int x)
{
    struct S t = {x, x, x, x};
    *s = t;
}
