/* A store of a constant stores the immediate (movl $100, g(%rip); movb $65, -1(%rbp)), as
 * clang does at every level: no movl $100, %eax first.  A byte store takes the constant's
 * low byte.
 *
 * Why: Dhrystone's Proc5 was four instructions where clang's is one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: f: \tmovl\t\$100, g\(%rip\)
 * TEXT: f: \tmovb\t\$65, c\(%rip\)
 * TEXT: f: \tmovb\t\$-1, c\(%rip\)
 * NO-TEXT: f: \tmovl\t\$100, %e[a-z]+
 */
int g;
char c;
void f(void)
{
    g = 100;
    c = 'A';
    c = (char)255;
}
