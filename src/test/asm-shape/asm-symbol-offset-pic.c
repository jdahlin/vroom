/* A symbol and an offset is an immediate operand of an asm statement, also of a symbol that other accesses take from
 * the GOT: the template prints the sum.
 *
 * Why: under -fPIC from -O1 the sum was an instruction of its own, and the statement was refused (Linux's jump labels
 * name a byte of a structure so).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fPIC
 * LEVEL: -O0 -O1 -O2 -O3
 * MATCH: constant: leaq\tboot\+5\(%rip\), %rax
 * MATCH: either: cmpq\t\$boot\+5, %rax
 * MATCH: jump: leaq\tboot\+5\(%rip\), %rax
 */
struct bytes {
    unsigned char b[16];
} boot;
void constant(void)
{
    __asm__("leaq\t%c0(%%rip), %%rax" : : "i"(&boot.b[5]) : "rax");
}
void either(void)
{
    __asm__("cmpq\t%0, %%rax" : : "ri"(&boot.b[5]) : "cc");
}
int jump(void)
{
    __asm__ goto("leaq\t%c0(%%rip), %%rax"
                 :
                 : "i"(&boot.b[5])
                 : "rax"
                 : out);
    return 0;
out:
    return 1;
}
