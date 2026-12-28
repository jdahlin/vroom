/* The integers side by side in memory that a sum adds up are the lanes of vectors (load-sums), and a
 * vector of ints times one constant uses the constant as it is: it was copied and shifted for its
 * odd lanes each time, though all four are alike.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: eight: paddd
 * NO-MATCH: eight: addl[^:]*addl
 * MATCH: longs: paddq
 * MATCH: scaled: pmuludq
 * NO-MATCH: scaled: psrldq
 * NO-MATCH: scaled: xmm15
 */
extern "C" int eight(const int *p)
{
    return p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + p[7];
}

extern "C" long longs(const long *p)
{
    return p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + p[7];
}

extern "C" void scaled(int *p, int n)
{
    for (int i = 0; i < n; i++)
        p[i] *= 914237;
}
