/* a vector of 16-bit numbers that two branches give, or that a loop carries: a block parameter of i16x8, or a select
   of two (doc/SPEC-vir.md 7.5.1a), which VIR's verifier refused */
typedef unsigned short H __attribute__((vector_size(16)));

__attribute__((noinline)) H chosen(H a, H b, int c)
{
    H r = c > 3 ? a + b : a - b;
    return r;
}
__attribute__((noinline)) H carried(H a, H b, int n)
{
    H r = a;
    for (int i = 0; i < n; i++)
        r = r * b + a;
    return r;
}

int main()
{
    H a = {1, 65535, 3, 40000, 5, 6, 7, 8};
    H b = {10, 20, 30, 40000, 50, 60, 70, 80};
    H sum = chosen(a, b, 4), difference = chosen(a, b, 3);
    H none = carried(a, b, 0), three = carried(a, b, 3);
    for (int i = 0; i < 8; i++) {
        unsigned short r = a[i];
        if (none[i] != r)
            return 1;
        for (int k = 0; k < 3; k++)
            r = static_cast<unsigned short>(unsigned{r} * b[i] + a[i]);
        if (three[i] != r)
            return 2;
        if (sum[i] != static_cast<unsigned short>(a[i] + b[i]))
            return 3;
        if (difference[i] != static_cast<unsigned short>(a[i] - b[i]))
            return 4;
    }
    return 0;
}
