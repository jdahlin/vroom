/* A register is reloaded for the loop's header, and the loop's first sum writes it without
 * reading it: the slot is no operand of that sum (arch/x64/codegen/copies.cpp:
 * x64_load_operand_fold_at read d11's slot for d3 in d3 + d7). */
double D[64];
int gi;
unsigned char C[64];
short S[64];

__attribute__((noinline)) int ext(int x)
{
    gi += x;
    return x ^ gi;
}

__attribute__((noinline)) double sum(long i0, unsigned long i1, double d0,
                                     double d1, double d2, double d3, double d4,
                                     double d5, double d6, double d7, double d8,
                                     double d9, double d10, double d11,
                                     double d12, double d13, double d14,
                                     double d15)
{
    unsigned k0 = 0;
    while (i0 != i1 && k0++ < 3) {
        C[i0 & 63] = i1;
        if (i1 == 0)
            S[i0 & 63] = d13 > d11;
        i0 = -1;
    }
    int k1 = 3;
    do {
        long t = i0;
        i0 = i1;
        i1 = t + 1;
        d10 = d13 + (d3 + d7) * D[i0 & 63];
        i1 = ext(i0);
    } while (--k1 && d15 < 1.0);
    return d0 + d1 * 2 + d2 * 3 + d3 * 4 + d4 * 5 + d5 * 6 + d6 * 7 + d7 * 8 +
           d8 * 9 + d9 * 10 + d10 * 11 + d11 * 12 + d12 * 13 + d13 * 14 +
           d14 * 15 + d15 * 16;
}

int main(void)
{
    for (int i = 0; i < 64; i++)
        D[i] = (i % 9) * .25 - 1;
    double r = sum(-1, 8, 0.25, 0.0, 3.0, 0.25, -1.5, 0.0, 1.0, 0.0, 0.25, 1.0,
                   -1.5, 0.0, 3.0, 0.25, 0.0, -1.5);
    return r != 46;
}
