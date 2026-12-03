/* a register variable or clobber that names a register x86-64 does not have
   (clang's isValidGCCRegisterName) */
/* diag-flags: --target=x86_64-linux-gnu */
long f(long a)
{
    register long x __asm__("x0") = a;
    register long y __asm__("r7") = a;
    register long z __asm__("r15") = a;
    __asm__("" : "+r"(x), "+r"(y), "+r"(z) : : "sil", "st(1)", "r9d", "flags",
            "memory", "cc");
    return x + y + z;
}
