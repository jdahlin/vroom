/* c[j] += a[3] * b[j] where a[3] is one of the elements stored: the vector loop loads a[3] once in
 * front, so the check of the ranges has to choose the scalar loop, wherever a[3] lies.  The
 * pointers are loaded in front of the loop (vir/pass/vectorize.cpp: reads_memory). */
__attribute__((noinline)) static void scale(double **rows, const double *b,
                                            int n)
{
    double *c = rows[0], *a = rows[1];
    for (int j = 0; j < n; j++)
        c[j] += a[3] * b[j];
}

int main(void)
{
    enum { N = 37, SIZE = N + 16 };
    double b[N];
    for (int j = 0; j < N; j++)
        b[j] = 1 + (j % 3) * 0.25;
    for (int at = -5; at < N + 4; at++) {
        double got[SIZE], want[SIZE];
        for (int j = 0; j < SIZE; j++)
            got[j] = want[j] = j * 0.5 + 1;
        double *rows[2] = {got + 8, got + 8 + at - 3};
        scale(rows, b, N);
        for (int j = 0; j < N; j++) {
            volatile double factor = want[8 + at];
            want[8 + j] += factor * b[j];
        }
        for (int j = 0; j < SIZE; j++)
            if (got[j] != want[j])
                return 1;
    }
    return 0;
}
