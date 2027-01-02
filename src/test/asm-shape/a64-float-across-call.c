/* A double that is needed after a call stays in one of the registers that calls keep, with unwind tables too, which say
 * where the caller's is.
 *
 * Why: each round of such a loop loaded and stored both on the stack.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -funwind-tables
 * MATCH: f: \tstp\td9, d8, \[x29, #-32\]
 * MATCH: f: \t\.cfi_offset b8, -40
 * MATCH: f: \tldp\td9, d8, \[x29, #-32\]
 * NO-MATCH: f: \tldr\td
 */
double g(void);

double f(double a, int n)
{
    double s = 0;
    for (int i = 0; i < n; i++)
        s += a * g();
    return s;
}
