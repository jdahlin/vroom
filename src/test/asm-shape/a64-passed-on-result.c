/* What a call returned is kept in a register and is still in x0: the next call takes it from there.
 *
 * Why: the value has one home from the first call to the sum, and the allocator made the move back.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: twice: \tmov\tx19, x0\n\tbl\tg
 * NO-MATCH: twice: mov\tx0, x19
 * (written in between: it is moved)
 * MATCH: other: mov\tx0, x19
 */
int g(int);
int twice(int x)
{
    int a = g(x);
    int b = g(a);
    return a + b;
}
int other(int x)
{
    int a = g(x);
    int b = g(7);
    return g(a) + b + a;
}
