/* A library's checks report and stop.  Inlined, the same report is made in many
 * places: one block does it (merge-blocks).  One of other text stays apart.
 * So does one `return 1` for the many of a function, which were a move and a jump each.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z3sumPKiiii: call: 1
 * COUNT: _Z3twoPKiii: call: 2
 * COUNT: _Z4kindiPKi: movl\t\$1, %eax: 1
 */
[[noreturn]] void report(const char *format, const char *what);

static inline int at(const int *p, int n, const char *what)
{
    if (n < 0)
        report("%s", what);
    return p[n];
}

int sum(const int *p, int a, int b, int c)
{
    return at(p, a, "index") + at(p, b, "index") + at(p, c, "index");
}

int two(const int *p, int a, int b)
{
    return at(p, a, "index") + at(p, b, "other");
}

int kind(int k, const int *p)
{
    if (k == 3)
        return 1;
    if (p[0] > k) {
        if (p[1] == 9)
            return 1;
        if (p[2] < k)
            return p[3];
        return 1;
    }
    if (p[4] == 5)
        return p[5];
    return 1;
}
