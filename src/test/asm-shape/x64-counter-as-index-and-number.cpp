/* A loop's int counter that is an index and a number at once is one register of 64 bits, and what
 * reads the number reads the low half of that register itself.
 *
 * Why: the counter was extended for every access (movslq twice a round for p[i] = q[i - 1] + i),
 * and the low half of a 64-bit counter was copied to a register of its own before each sum.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -fno-vectorize -fno-unroll-loops
 * TEXT: sum: \tleal\t\(%r\w+,%r\w+,1\), %e\w+
 * NO-TEXT: sum: movslq\t%eax
 * NO-TEXT: sum: movslq(.|\n)*movslq
 * NO-TEXT: sum: \tmovl\t%e\w+, %e\w+\n\t(leal|addl)
 * NO-TEXT: scaled: movslq(.|\n)*movslq
 * the low half of a parameter's register, read by operations alone, is no copy
 * NO-TEXT: low: \tmovl\t%e\w+, %e
 *
 * keep, never: a counter that is a number alone stays one of 32 bits
 * WITHOUT: number: movslq
 * a search that returns its counter reads the low half too (widen-counters)
 * NO-TEXT: search: movslq
 */
extern "C" {
void sum(int *p, const int *q, int n)
{
    for (int i = 1; i < n; i++)
        p[i] = q[i - 1] + i;
}
void scaled(int *p, const int *q, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = q[i] * i;
}
void low(int *p, long n, int k)
{
    for (long i = 0; i < n; i++)
        p[i] = static_cast<int>(i) + k;
}
unsigned number(int n)
{
    unsigned s = 0;
    for (int i = 0; i < n; i++)
        s ^= i * 7;
    return s;
}
int search(const int *q, int n, int v)
{
    int i = 0;
    for (; i < n; i++)
        if (q[i] == v)
            break;
    return i;
}
}
