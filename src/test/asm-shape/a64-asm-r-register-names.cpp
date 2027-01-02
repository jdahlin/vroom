/* [ext:gnu_asm_statements] r0 to r30 are other names of arm64's x0 to x30, as
 * in clang: a clobber of r19 has x19 saved, and a variable in r5 is in x5
 * (LibreOffice's callVirtualFunction).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O0 -O2
 * MATCH: _Z8clobbersv: \tst[rp]\tx19[, ](?:.*\n)*?// clobbered
 * MATCH: _Z8variablel: // in x5\n
 */
void clobbers()
{
    asm volatile("// clobbered" ::: "r0", "r19", "r30", "memory");
}

void variable(long value)
{
    register long in_register asm("r5") = value;
    asm volatile("// in %0" ::"r"(in_register));
}
