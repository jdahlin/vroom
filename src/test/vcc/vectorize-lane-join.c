/* Vectors made out of scalar loads (strided and indexed reads): four 32-bit lanes and two
   64-bit ones, integers and floats, the lanes in order, and the loop's index after the vector
   iterations (the remainder starts where they end). */
int printf(const char *, ...);

#define N 203

static float fa[2 * N], fb[2 * N];
static int ia[2 * N], ib[2 * N];
static double da[2 * N], db[2 * N];
static int ix[N];

__attribute__((noinline)) static void strided_float(float *restrict x, const float *y, int n)
{
    for (int i = 0; i < n; i++)
        x[i] = y[2 * i] + 1.0f;
}

__attribute__((noinline)) static void strided_int(int *restrict x, const int *y, int n)
{
    for (int i = 0; i < n; i++)
        x[i] = y[3 * i] + 2;
}

__attribute__((noinline)) static void strided_double(double *restrict x, const double *y, int n)
{
    for (int i = 0; i < n; i++)
        x[i] = y[2 * i] + 0.5;
}

__attribute__((noinline)) static int indexed(int n)
{
    int i;

    for (i = 0; i < n; i++)
        ia[N + i] = ib[ix[i]] + i;
    return i;
}

int main(void)
{
    int bad = 0;

    for (int i = 0; i < 2 * N; i++) {
        fb[i] = (float)(i * 7 % 13);
        ib[i] = i * 5 % 31;
        db[i] = (double)(i * 3 % 11);
    }
    for (int i = 0; i < N; i++)
        ix[i] = (i * 17) % N;
    for (int n = 0; n <= 70; n += 1) {
        strided_float(fa, fb, n);
        strided_int(ia, ib, n);
        strided_double(da, db, n);
        for (int i = 0; i < n; i++) {
            bad += fa[i] != fb[2 * i] + 1.0f;
            bad += ia[i] != ib[3 * i] + 2;
            bad += da[i] != db[2 * i] + 0.5;
        }
        bad += indexed(n) != n;
        for (int i = 0; i < n; i++)
            bad += ia[N + i] != ib[ix[i]] + i;
    }
    printf("%d\n", bad);
    return bad != 0;
}
