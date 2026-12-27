/* -mstrict-align: an initializer's elements are stored at their own alignment, not at the variable's.
 *
 * Why: the store of each element claimed the alignment of the whole variable, so merge-stores made one
 * word of s[1] to s[4]: a store at address 1 modulo 16, which traps.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mstrict-align
 * MATCH: elements: strb
 * NO-MATCH: elements: \bstur\s
 * MATCH: members: strb
 * NO-MATCH: members: \bstur\s
 */
void use(void *);

void elements(char x)
{
    _Alignas(16) char s[16] = {x, 1, 2, 3, 4, x, x, x, x, x, x, x, x, x, x, x};
    use(s);
}

struct members {
    char c0, c1, c2, c3, c4, c5, c6, c7;
};

void members(char x)
{
    _Alignas(16) struct members s = {x, 1, 2, 3, 4, x, x, x};
    use(&s);
    s.c1 = 5;
    s.c2 = 6;
    s.c3 = 7;
    s.c4 = 8;
    use(&s);
}
