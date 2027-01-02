/* Three elements in a row: one sum of the base and the index, and an ldp of two.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * COUNT: sum: \tadd\tx: 1
 * MATCH: sum: \tldp\tw\d+, w\d+, \[x0\]
 * MATCH: sum: \tldr\tw\d+, \[x0, #8\]
 */
int sum(const int *p, long i)
{
    return p[i] + p[i + 1] + p[i + 2];
}
