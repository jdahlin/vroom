/* Sums of bytes and shorts: widened with the sign (sshll) and added in pairs (saddlp, uaddlp), each of the four
 * vectors of a round to a sum of its own.
 *
 * Products of bytes are smull, distances of bytes uabdl, both added in pairs.  Sixteen rounds are two vectors without a
 * loop: a trip was four vectors, which sixteen bytes never fill, and the loop was scalar.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: signed_bytes: (\.inst\t0xf08a484\n\t\.inst\t0x4e602884\n\t\.inst\t0x4ea484\d\d\n[^.]*){4}
 * MATCH: shorts: (\.inst\t0x6e602884\n\t\.inst\t0x4ea484\d\d\n[^.]*){4}
 * MATCH: products: (\.inst\t0xe25c084\n\t\.inst\t0x4e602884\n\t\.inst\t0x4ea484\d\d\n[^.]*){4}
 * MATCH: sixteen: \.inst\t0x2e2[^\n]*\n\t\.inst\t0x6e602800
 * NO-MATCH: sixteen: \tldrb|\tb\.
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
int products(const signed char *p, const signed char *q, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += p[i] * q[i];
    return sum;
}
unsigned sixteen(const unsigned char *p, const unsigned char *q)
{
    unsigned sum = 0;
    for (int i = 0; i < 16; i++) {
        int apart = p[i] - q[i];
        sum += apart < 0 ? -apart : apart;
    }
    return sum;
}
