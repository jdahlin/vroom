/* A constant stored through an indexed address is the instruction's immediate (movl $1, (%rax,%rdi,4)),
 * not a register loaded with it first (movq $1, %r11; movl %r11d, ...).
 *
 * Why: llvm-test-suite Stanford/Puzzle at -O1, 1.59x clang's instructions: each `puzzl[k] = 1`
 * and `= 0` cost two instructions instead of one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: set: \tmovl\t\$1, \(%r\w+,%r\w+,4\)
 * TEXT: set: \tmovl\t\$0, \(%r\w+,%r\w+,4\)
 * NO-TEXT: set: %r11
 */
int a[100];
void set(int i, int j)
{
    a[i] = 1;
    a[j] = 0;
}
