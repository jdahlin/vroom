/*
 * A short loop that a 64-byte line would cut in two begins at the next line: a processor
 * takes a line's instructions at a time, and Shootout/sieve's inner loop of 17 bytes ran at two
 * thirds of its speed across two.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: short_loop: \.p2align\s+4\n\s+\.p2align\s+6,,[0-9]+
 * NO-TEXT: long_loop: 6,,
 */
void short_loop(char *a, long step)
{
    for (long k = step; k <= 8192; k += step)
        a[k] = 0;
}
long long_loop(long *a, long *b, long n)
{
    long s = 0;

    for (long i = 0; i < n; i++) {
        a[i] = b[i] * 3 + s;
        b[i + 1000] = a[i + 2000] ^ s;
        s += a[i + 3000] / 5;
    }
    return s;
}
