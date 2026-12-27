/*
 * A register stepped in place is an add, not a lea, where nothing reads the flags behind it: on
 * Zen 5 a loop whose counter a lea steps ran at 2.0 cycles a round for 1.36, by where it lay
 * (Stanford/IntMM).  And a loop with a float operation on memory, which is text of the lowering's
 * own, still begins at the next line when a line would cut it (Stanford/FloatMM).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: column_sum: addq\s+\$164, %r
 * NO-TEXT: column_sum: lea[lq]\s+-?[0-9]*\((%r[a-z0-9]+)\), \1
 * NO-TEXT: column_sum: leal
 * MATCH: float_sum: \.p2align\s+4\n\s+\.p2align\s+6,,[0-9]+
 * MATCH: float_sum: mulss\s+[0-9]*\(
 */
int column_sum(const int *a, const int *b)
{
    int s = 0;

    for (long i = 0; i < 40; i++)
        s += a[i] * b[41 * i];
    return s;
}
float float_sum(const float *a, const float *b)
{
    float s = 0;

    for (long i = 0; i < 40; i++)
        s += a[i] * b[41 * i];
    return s;
}
