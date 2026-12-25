/* diag-vxx-flags: -std=c++17 -S -o /dev/null --target=x86_64-linux-gnu */
/* sema2: [ext:gnu_asm]: a variable of a general register under a vector
   constraint, and one of a vector register, are refused, not ignored */
long general(long value)
{
    register long x asm("rbx") = value;
    asm("" : "+x"(x));
    return x;
}
double vector(double value)
{
    register double x asm("xmm3") = value;
    asm("" : "+x"(x));
    return x;
}
