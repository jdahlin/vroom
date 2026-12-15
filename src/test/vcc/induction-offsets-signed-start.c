/* A counter that starts below zero walks an array through a pointer into its middle: the byte
   offset the optimizer keeps of it starts as the sign extension of the start (not its zero
   extension), at every start from -50 to 49, and for strides 1, 2 and 4 bytes' worth. */
int printf(const char *, ...);

static int ints[100];
static short shorts[100];
static double doubles[100];

__attribute__((noinline)) static long total(const int *mid, int start)
{
    long s = 0;

    for (int i = start; i < 50; i++)
        s += mid[i] * 3 + i;
    return s;
}

__attribute__((noinline)) static long total_short(const short *mid, int start)
{
    long s = 0;

    for (int i = start; i < 50; i++)
        s += mid[i] - i;
    return s;
}

__attribute__((noinline)) static double total_double(const double *mid, int start)
{
    double s = 0;

    for (int i = start; i <= 49; i++)
        s += mid[i];
    return s;
}

int main(void)
{
    int bad = 0;

    for (int i = 0; i < 100; i++) {
        ints[i] = i * 5 % 17;
        shorts[i] = (short)(i * 7 % 13);
        doubles[i] = i % 4;
    }
    for (int start = -50; start < 50; start++) {
        long e = 0, f = 0;
        double d = 0;

        for (int i = start; i < 50; i++) {
            e += ints[50 + i] * 3 + i;
            f += shorts[50 + i] - i;
            d += doubles[50 + i];
        }
        bad += total(ints + 50, start) != e;
        bad += total_short(shorts + 50, start) != f;
        bad += total_double(doubles + 50, start) != d;
    }
    printf("%d\n", bad);
    return bad != 0;
}
