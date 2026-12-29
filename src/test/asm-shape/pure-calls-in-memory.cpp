/* A pure or const function whose result is an object in memory writes that object: its call stays
 * where nothing else reads the result (doc/CODEGEN-miscompiles.md, 2026-12-29).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: _Z5firstRK6Number: \tcallq\t_Z5largeRK6Number
 * MATCH: _Z6lengthl: \tcallq\t_Z4widel
 */
struct Number {
    int value;
    ~Number();
};
struct Wide {
    long a, b, c, d;
};
__attribute__((pure)) Number large(const Number &a);
__attribute__((const)) Wide wide(long x);

int first(const Number &a)
{
    return large(a).value;
}
long length(long x)
{
    Wide w = wide(x);
    return w.a + w.d;
}
