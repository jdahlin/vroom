/* A float sum is added in the scalar loop's order, whatever the vector loop does: values whose sum
   depends on the order (a large one first, then many small ones) give the same bits as plain
   scalar code, for lengths that leave 0 to 7 elements for the scalar loop. */
int printf(const char *, ...);

static float a[1100];

__attribute__((noinline)) static float sum(const float *p, int n)
{
    float s = 0;

    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

int main(void)
{
    int bad = 0;

    a[0] = 16777216.0f;
    for (int i = 1; i < 1100; i++)
        a[i] = 1.0f + (float)(i % 3) * 0.25f;
    for (int n = 1000; n < 1100; n++) {
        volatile float s = 0;
        float e;

        for (int i = 0; i < n; i++)
            s = s + a[i];
        e = s;
        bad += sum(a, n) != e;
    }
    printf("%d\n", bad);
    return bad != 0;
}
