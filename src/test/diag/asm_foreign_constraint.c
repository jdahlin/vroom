/* x86-64's asm constraint letters on arm64: one error per asm statement, at
   the first invalid output or else input (clang's validate*Constraint) */
double f(double x, long y)
{
    double r;
    long s;
    __asm__("fsqrt" : "=t"(r) : "0"(x), "u"(x));
    __asm__("" : "=r"(s) : "a"(y), "D"(y));
    __asm__("" : "=r"(s) : "Upa"(y), "S"(y));
    return r + (double)s;
}
