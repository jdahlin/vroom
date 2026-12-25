/* AAPCS64 C.12: a class of at most 8 bytes is in one general register, one of
 * 16 in two; the signature names as many register classes as it has pieces,
 * which VIR's verifier checks.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fvir-verify
 * MATCH: _Z3one3One: \tret\n
 * MATCH: _Z3two3Two: \tmov\tx0, x1\n
 * MATCH: _Z4callPF3One3TwoES0_: \tbl?r\tx\d+\n
 */
struct One {
    int a;
    char b;
};
struct Two {
    long a, b;
};

One one(One x)
{
    return x;
}
long two(Two x)
{
    return x.b;
}
int call(One (*f)(Two), Two x)
{
    return f(x).a;
}
