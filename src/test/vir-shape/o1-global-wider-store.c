// -O1: a store wider than a scalar global is not inside it, and a store or copy into the frame
// is not a global: the byte stored to a char global is what the load after them reads.
// Why: Dhrystone's Char2Glob = 'B' and the loop that reads it after int and pointer stores
// through PtrGlb, and string copies into locals (clang's BasicAA does the same).
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: wider: load.*@c2: 0
// COUNT: frame: load.*@c2: 0
struct R {
    struct R *p;
    int i;
};
char c2;
struct R *g;
int wider(struct R *q)
{
    c2 = 66;
    q->i = 5;
    q->p->p = q;
    return c2;
}
int frame(void)
{
    char a[16];

    c2 = 66;
    __builtin_memcpy(a, "0123456789abcde", 16);
    return c2;
}
