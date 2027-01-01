/* At -O1 and the levels for size a function has one epilogue that its returns share, and the two ways of an
 * interpreter's `if` have one dispatch: a copy saves only time.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -Os -Oz
 * COUNT: find: ^\tretq: 1
 * COUNT: run: ^\tjmpq?\t\*: 3
 */
int work(int, int), other(int), all(int *);
int find(int a, int b, int c)
{
    int r = work(a, b);

    if (r == c)
        return other(r) + a;
    r += work(r, c);
    if (r == a)
        return other(b) + c;
    return work(r, a) + b;
}
long run(const unsigned short *code, long *stack)
{
    static const void *const table[] = {&&op_jump_if, &&op_push, &&op_end};

    goto *table[*code & 255];
op_jump_if:
    if (*--stack)
        code += *code >> 8;
    else
        other(1);
    code++;
    goto *table[*code & 255];
op_push:
    *stack++ = *code++ >> 8;
    goto *table[*code & 255];
op_end:
    return stack[-1];
}
