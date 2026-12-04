/* a register variable or clobber that names a register arm64 does not have
   (clang's isValidGCCRegisterName) */
long f(long a)
{
    register long x __asm__("rax") = a;
    register long y __asm__("x31") = a;
    register long z __asm__("r16") = a;
    __asm__("" : "+r"(x), "+r"(y), "+r"(z) : : "xmm0", "x5", "v31", "unwind",
            "memory", "cc");
    return x + y + z;
}
