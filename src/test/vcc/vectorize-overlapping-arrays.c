/* The vectorizer's run-time check of two accesses that step by one element: arrays that
   overlap at every distance from -9 to 9 elements (stores behind and ahead of the reads, closer
   than a vector and farther) must give the scalar loop's result.  The reference is a loop
   through volatile pointers, which stays scalar. */
int printf(const char *, ...);

__attribute__((noinline)) static void shifted(float *x, const float *a, int n)
{
    for (int i = 0; i < n; i++)
        x[i] = a[i + 8] * 0.5f + a[i];
}

static void reference(float *x, const float *a, int n)
{
    volatile float *vx = x;
    volatile const float *va = a;

    for (int i = 0; i < n; i++)
        vx[i] = va[i + 8] * 0.5f + va[i];
}

static float one[160], two[160];

int main(void)
{
    int bad = 0;

    for (int d = -9; d <= 9; d++) {
        for (int n = 0; n < 70; n += 7) {
            for (int i = 0; i < 160; i++)
                one[i] = two[i] = (float)(i * 3 % 17);
            shifted(one + 20 + d, one + 20, n);
            reference(two + 20 + d, two + 20, n);
            for (int i = 0; i < 160; i++)
                if (one[i] != two[i])
                    bad++;
        }
    }
    printf("%d\n", bad);
    return bad != 0;
}
