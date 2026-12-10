// An over-aligned local beside a variable length array: the frame is
// addressed from x28, which the allocation must leave alone under pressure.
typedef unsigned long word;


static __attribute__((noinline)) int aligned(int depth, int n, int a, int b,
                                          int c, int d, int g, int h)
{
    alignas(64) volatile char fixed[73];
    alignas(256) volatile char variable[n];
    if ((word)fixed % 64 || (word)variable % 256) return 1;
    fixed[0] = depth; fixed[72] = g;
    variable[0] = h; variable[n - 1] = n;
    if (depth && aligned(depth - 1, n + 1, a, b, c, d, g, h)) return 2;
    if (fixed[0] != depth || fixed[72] != g || variable[0] != h || variable[n-1] != n)
        return 3;
    return a + b + c + d == 10 ? 0 : 4;
}

int main()
{
    return aligned(3, 21, 1, 2, 3, 4, 5, 6) != 0;
}
