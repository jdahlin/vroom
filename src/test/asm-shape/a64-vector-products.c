/* A product added to a sum of its own round is one mla; to a sum that the loop carries, mul and add.
 *
 * Why: mla waits for its sum a cycle longer than add does (Apple's M4: 3 cycles and 2), which a loop that
 * carries the sum waits for each round; where each round begins a sum, the instruction less is what counts.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: fresh: \.inst\t0x4ea[0-9a-f]9[4-7]
 * MATCH: less: \.inst\t0x6ea[0-9a-f]9[4-7]
 * MATCH: carried: \.inst\t0x4ea[0-9a-f]9[c-f]
 * NO-MATCH: carried: \.inst\t0x4ea[0-9a-f]9[4-7]
 */
void fresh(int *restrict o, const int *restrict a, const int *restrict b, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = a[i] * b[i] + a[i + 100] * b[i + 100];
}
void less(int *restrict o, const int *restrict a, const int *restrict b, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = a[i + 100] - a[i] * b[i];
}
int carried(const int *restrict a, const int *restrict b, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += a[i] * b[i];
    return sum;
}
