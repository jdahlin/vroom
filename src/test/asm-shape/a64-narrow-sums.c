/* Sums of bytes and shorts: widened with the sign (sshll) and added in pairs (saddlp, uaddlp), each of the four
 * vectors of a round to a sum of its own.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: signed_bytes: (\.inst\t0xf08a484\n\t\.inst\t0x4e602884\n\t\.inst\t0x4ea484\d\d\n[^.]*){4}
 * MATCH: shorts: (\.inst\t0x6e602884\n\t\.inst\t0x4ea484\d\d\n[^.]*){4}
 */
int signed_bytes(const signed char *p, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += p[i];
    return sum;
}
int shorts(const unsigned short *p, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += p[i];
    return sum;
}
