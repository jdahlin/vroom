/*% skip when=os:emscripten why=WebAssembly has no _BitInt of more than 128 bits (clang refuses it) */
/* What only the walk over C's tree had code for, before C's lowering made every function (doc/PLAN-c-lowering.md).  With
   -frounding-math: a literal of a wide type is a constant there as well. */
//% flags -std=c23 -frounding-math -Wno-unused-value
typedef unsigned Words[4];
struct Large {
    unsigned x[4];
};

/* the value of a bit cast is an array */
static unsigned array_of(struct Large whole)
{
    return __builtin_bit_cast(struct Large, __builtin_bit_cast(Words, whole))
        .x[3];
}

/* a computed goto in a function that takes no label's address */
static int nowhere(void *to)
{
    if (to)
        goto *to;
    return 7;
}

/* an array's length is a variable of the statement expression that is the pointer */
static const int table[3][2] = {{0, 1}, {2, 3}, {4, 5}};
static int lengths_within(void)
{
    return (*({
        int columns = 2;
        (const int(*)[3][columns])table;
    }))[2][1];
}

/* a compound literal in a parameter's type */
static int *kept;
static int keep(int *p)
{
    kept = p;
    return 1;
}
static int parameter(int a, int unused[keep((int[2]){a, a + 2})])
{
    return kept[0] * 10 + kept[1];
}

static int wide(unsigned _BitInt(193) a)
{
    return (int)((a + 1) >> 190);
}

int main(void)
{
    int one[1] = {0};
    if (array_of((struct Large){{1, 2, 3, 4}}) != 4)
        return 1;
    if (nowhere(0) != 7)
        return 2;
    if (lengths_within() != 5)
        return 3;
    if (parameter(1, one) != 13 || parameter(2, one) != 24)
        return 4;
    if (wide(((unsigned _BitInt(193))1 << 192) - 1) != 4)
        return 5;
    return 0;
}
