/* Records passed and returned by value as AAPCS64 (and the System V x86-64
 * ABI) pass them: one or two words in registers, a 16-aligned pair from an
 * even register, the words on the stack once the registers run out, a record
 * over 16 bytes by reference to the caller's copy (which the callee may
 * change), and a result over 16 bytes through x8, also as a call's result
 * written straight into an element of the caller's own result. */
#define NOINLINE __attribute__((noinline))

struct s3 {
    char a, b, c;
};
struct s12 {
    int a, b, c;
};
struct s16 {
    long a, b;
};
struct aligned16 {
    long x __attribute__((aligned(16)));
    long y;
};
struct big {
    long v[5];
};
struct two_big {
    struct big first, second;
};

static NOINLINE struct s12 make12(int x)
{
    struct s12 r = {x, x + 1, x + 2};
    return r;
}

static NOINLINE struct big make_big(long x)
{
    struct big r = {{x, 1, 2, 3, x * 2}};
    return r;
}

/* the second result is a call's, made in place */
static NOINLINE struct two_big make_two(long x)
{
    struct two_big r = {make_big(x), make_big(x + 1)};
    return r;
}

/* k takes x2, then the 16-aligned record x4-x5 (x3 skipped), e x6-x7; g and h no longer fit: the stack */
static NOINLINE long spread(struct s3 a, struct s12 b, int k,
                            struct aligned16 c, struct s16 e, struct s16 g,
                            struct s16 h, struct s3 i)
{
    return a.a + a.c + b.c + k + c.x + c.y + e.b + g.a + h.b + i.c;
}

/* the callee changes its copy: the caller's object stays */
static NOINLINE long by_reference(struct big b)
{
    b.v[0] += 100;
    return b.v[0] + b.v[4];
}

/* a tail call whose result goes through x8 to another place: not a jump */
static NOINLINE struct big forwarded(long x)
{
    return make_big(x + 1);
}

int main(void)
{
    struct s3 a = {1, 2, 3};
    struct aligned16 c = {5, 6};
    struct s16 e = {1, 2};
    struct s12 b = make12(10);
    struct big d = make_big(7);
    struct two_big t = make_two(20);

    if (b.a != 10 || b.c != 12 || d.v[0] != 7 || d.v[4] != 14)
        return 1;
    if (spread(a, b, 4, c, e, e, e, a) != 1 + 3 + 12 + 4 + 5 + 6 + 2 + 1 + 2 + 3)
        return 2;
    if (by_reference(d) != 121 || d.v[0] != 7)
        return 3;
    if (forwarded(3).v[0] != 4 || forwarded(3).v[4] != 8)
        return 4;
    if (t.first.v[0] != 20 || t.second.v[0] != 21 || t.second.v[4] != 42)
        return 5;
    return 0;
}
