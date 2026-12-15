/* The vector loop holds two vector iterations: every trip count from 0 to 40 (the vector loop
   runs from 8 elements, the scalar one takes the rest), a sum (its accumulator passes from one
   copy to the next), a loop that reads its own index (the second copy's lanes are four more),
   a store that an earlier load of the same array precedes, and strides of 1 and 2. */
int printf(const char *, ...);

static int x[64], y[64], z[64];
static float f[64], g[64];

__attribute__((noinline)) static int sum(const int *a, int n)
{
    int s = 0;

    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}

__attribute__((noinline)) static void index_fill(int *a, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = i * 3 + 1;
}

__attribute__((noinline)) static void in_place(int *a, const int *b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = a[i] + b[i];
}

__attribute__((noinline)) static void scale(float *a, const float *b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = b[i] * 2.0f + a[i];
}

int main(void)
{
    int bad = 0;

    for (int n = 0; n <= 40; n++) {
        int expect = 0;

        for (int i = 0; i < 64; i++) {
            x[i] = i * 7 % 11;
            y[i] = i % 5;
            z[i] = -1;
            f[i] = (float)(i % 9);
            g[i] = 1.5f;
        }
        for (int i = 0; i < n; i++)
            expect += x[i];
        bad += sum(x, n) != expect;
        index_fill(z, n);
        for (int i = 0; i < 64; i++)
        {
            int want = -1;

            if (i < n)
                want = i * 3 + 1;
            bad += z[i] != want;
        }
        in_place(x, y, n);
        for (int i = 0; i < 64; i++)
        {
            int want = i * 7 % 11;

            if (i < n)
                want += i % 5;
            bad += x[i] != want;
        }
        scale(g, f, n);
        for (int i = 0; i < 64; i++)
        {
            float want = 1.5f;

            if (i < n)
                want = (float)(i % 9) * 2.0f + 1.5f;
            bad += g[i] != want;
        }
    }
    printf("%d\n", bad);
    return bad != 0;
}
