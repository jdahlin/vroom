/* vtest suite debug-values: at the line marked STOP a debugger prints the same
   values from vcc's -g -O0 program as from clang's */
struct wide {
    long v[6];
};
struct pair {
    int x;
    const char *name;
};
int counter = 41;
static double ratio = 2.5;
struct wide spread = {{1, 2, 3, 4, 5, 6}};

__attribute__((noinline)) static long by_value(struct wide w)
{
    return w.v[5]; /* (a large parameter: arm64 passes its address) */
}
struct pair origin = {3, "o"};

__attribute__((noinline)) static int work(int a, long b, struct pair q, char c,
                                          double d, int e, int f, int g, long eighth,
                                          struct wide stacked)
{
    static int calls = 6;
    int local = a + 1;
    long list[3] = {b, b + 1, b + 2};
    struct pair copy = q;
    char big[200];

    struct wide big_one = {{q.x, a}};
    _Alignas(64) int over = 9;
    int count = a;
    int vla[count];

    vla[0] = 31;
    vla[count - 1] = (int)b;
    big[0] = c;
    calls++;
    counter += (int)by_value(spread) + (int)big_one.v[1] + over + vla[0];
    for (int i = 0; i < 2; i++)
        local += i;
    counter += local;
    return counter + (int)list[2] + copy.x + big[0] + (int)d; /* STOP */
}

int main(void)
{
    return work(10, 20, origin, 'A', ratio, 1, 2, 3, 8, spread) == 0;
}
/* PRINT a b q.x c d local list copy.x counter ratio origin.x calls over vla[0] vla[9] big_one.v[1] stacked.v[5] eighth */
