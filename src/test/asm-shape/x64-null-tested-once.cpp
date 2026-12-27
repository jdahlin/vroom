/* A pointer is tested for null once: a function that returns null on some paths, inlined into an
 * `if (S *s = find())`, goes from those paths to the else side, and a second test of a pointer the
 * branch above decided is gone.
 *
 * Why: SkCanvas::onDrawRect (Skia) had `xor r13, r13; test r13, r13; jne; jmp` once for each
 * return of image_to_mask.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: use: xorl	%e(\w+), %e\1\n	testq
 * MATCH: use: testq	%rax, %rax\n	je
 * MATCH: twice: testq
 * NO-MATCH: twice: testq(?:[^\n]*\n)*	testq
 */
struct S {
    int a;
};
extern "C" {
int g(S *);
S *look(S *);
bool ok(S *);
static S *find(S *p)
{
    if (!ok(p))
        return nullptr;
    S *q = look(p);
    if (!q)
        return nullptr;
    if (q->a == 3)
        return nullptr;
    return q;
}
int use(S *p)
{
    if (S *q = find(p))
        return g(q) + 1;
    return 0;
}
int twice(S *p)
{
    if (!p)
        return 0;
    g(p + 1);
    if (p)
        return g(p);
    return 7;
}
}
