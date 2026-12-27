/* A branch on a loaded byte compares it in memory: it is zero when its extension is.
 *
 * Why: movsbq and testl, and a register, in the loop of Shootout/sieve.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: set_flags: cmpb\t\$0, \(%r\w+,%r\w+,1\)
 * NO-TEXT: set_flags: movsb
 */
long set_flags(const signed char *p, long n, long *set)
{
    long *first = set;

    for (long i = 0; i < n; i++)
        if (p[i])
            *set++ = i;
    return set - first;
}
