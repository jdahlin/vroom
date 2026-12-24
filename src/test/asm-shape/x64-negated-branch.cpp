/* A branch on a negated condition is the compare and a jump.
 *
 * Why: the front end writes `!c`, and the condition of an early return, as a compare of c with
 * zero.  The simplifier knew only `xor c, 1`: 4,500 branches of Skia at -O1 were a compare, setcc,
 * movzbl, testl and the jump.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: pointer: set[a-z]+|movzbl
 * NO-MATCH: member: set[a-z]+|movzbl
 * NO-MATCH: less: set[a-z]+|movzbl
 */
struct S {
    S *next;
    int kind;
    bool done() const { return kind != 0; }
};
extern "C" int other(S *);
extern "C" int pointer(S *a)
{
    if (!a->next)
        return 7;
    return other(a);
}
extern "C" int member(S *a)
{
    if (!a->done())
        return other(a);
    return 3;
}
extern "C" int less(float a, float b, S *s)
{
    if (!(a < b))
        return other(s);
    return 3;
}
