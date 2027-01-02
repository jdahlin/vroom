/* Sums of products of bytes: widened to 16 bits, and pmaddwd multiplies and adds in pairs.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: products: \tv?pmaddwd
 * MATCH: mixed: \tv?pmaddwd
 */
int products(const signed char *p, const signed char *q, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += p[i] * q[i];
    return sum;
}
int mixed(const unsigned char *p, const signed char *q, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += p[i] * q[i];
    return sum;
}
