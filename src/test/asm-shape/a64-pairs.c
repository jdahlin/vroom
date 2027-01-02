/* Loads and stores side by side are one ldp or stp, of general, float and vector registers; a struct is
 * copied 32 bytes at a time.  Volatile accesses and ones with a store between that may be theirs stay.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: longs: \tldp\tx\d+, x\d+, \[x0\]
 * MATCH: ints: \tldp\tw\d+, w\d+, \[x0, #4\]
 * MATCH: signs: \tldpsw\tx\d+, x\d+, \[x0\]
 * MATCH: floats: \tldp\ts\d+, s\d+, \[x0, #4\]
 * MATCH: doubles: \tstp\td0, d1, \[x0, #-16\]
 * MATCH: stored: \tstp\tx1, x2, \[x0\]
 * NO-MATCH: volatiles: \tldp
 * NO-MATCH: between: \tldp
 * NO-MATCH: far: \tldp
 * COUNT: copy: \tldp\tq: 2
 * COUNT: copy: \tstp\tq: 2
 * NO-MATCH: copy: \tldr
 * COUNT: zero: \tstp\tq: 2
 */
typedef struct {
    long a[8];
} Eight;

long longs(const long *p)
{
    return p[0] * p[1];
}
int ints(const int *p)
{
    return p[2] * p[1];
}
long signs(const int *p)
{
    return (long)p[0] * (long)p[1];
}
float floats(const float *p)
{
    return p[1] * p[2];
}
void doubles(double *p, double a, double b)
{
    p[-2] = a;
    p[-1] = b;
}
void stored(long *p, long a, long b)
{
    p[0] = a;
    p[1] = b;
}
long volatiles(volatile long *p)
{
    return p[0] * p[1];
}
long between(long *p, long *q)
{
    long a = p[0];
    *q = 3;
    return a * p[1];
}
long far(const long *p)
{
    return p[64] * p[65];
}
void copy(Eight *a, const Eight *b)
{
    *a = *b;
}
void zero(Eight *a)
{
    *a = (Eight){0};
}
