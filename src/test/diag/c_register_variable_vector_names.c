//% flags --target=aarch64-linux-gnu
/* diag-mode: -c */ /* GNU local register variables: aarch64's b, h and q names of the vector
   registers (GCC's movi_1.c, movti_1.c) are register names, not "unknown
   register name"; a variable in a vector register is not compiled yet. */
void f(short *p)
{
    register short x asm("h8") = 1024;
    asm volatile("" : : "w"(x));
    *p = x;
}
