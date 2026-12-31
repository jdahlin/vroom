/* clang's preserve_none on x86-64: the integer arguments are in r12 to r15, then rdi on; an 8- or 16-bit one is in the first
 * of the C convention's; a function saves none of the registers, and a C function that calls one saves all it owes.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-asynchronous-unwind-tables
 * MATCH: add: \tleaq\t\(%r12,%r13,1\), %rax\n(.*\n)*\tretq
 * MATCH: small: \tmovsbq\t%dil, %rax\n
 * MATCH: next: \tjmpq\t\*\(%rcx,%rax,8\)
 * NO-MATCH: next: push|%rsp|callq
 * MATCH: from_c: \tpushq\t%r12\n
 * MATCH: from_c: \tpushq\t%r15\n
 * MATCH: from_c: \tpushq\t%rbx\n
 * MATCH: from_c: %r12\n(.*\n)*\tcallq\tadd
 * NO-MATCH: from_c: jmp
 */
#define NONE __attribute__((preserve_none))
typedef NONE long (*Step)(long *frame, long *stack, long state);
extern Step table[256];
NONE __attribute__((noinline)) long add(long a, long b)
{
    return a + b;
}
NONE long small(long a, signed char b)
{
    return b;
}
NONE long next(long *frame, long *stack, long state)
{
    stack[-2] += stack[-1];
    __attribute__((musttail)) return table[state & 255](frame, stack - 1,
                                                        state >> 8);
}
long from_c(long a, long b)
{
    return add(b, a);
}
