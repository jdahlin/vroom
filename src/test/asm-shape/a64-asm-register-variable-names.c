/* A register variable of arm64 may be named r0 to r30, which are x0 to x30.
 *
 * Why: the kernel's firmware calls write asm("r0"), and clang and gcc take it.  The name was once
 * not known, and the operand went to any register without a word.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * TEXT: third: mov\s+x3, x0
 * TEXT: kept: mov\s+x19, x0
 * TEXT: kept: str\s+x19
 */
void third(long x)
{
    register long r asm("r3") = x;
    asm volatile("hvc %0" ::"r"(r));
}
void kept(long x)
{
    register long r asm("r19") = x;
    asm volatile("hvc %0" ::"r"(r));
}
