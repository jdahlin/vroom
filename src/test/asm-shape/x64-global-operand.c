/* A global is its load's or store's memory operand, g(%rip), as clang writes it at every level:
 * no leaq of its address into a register first.  A thread-local or GOT symbol keeps its own
 * sequence (vcc-pic.py).
 *
 * Why: Dhrystone's Proc0 and richards' schedule read and write globals in every statement;
 * the leaq was one instruction more per access.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: f: \tleaq\tg\(%rip\)
 * TEXT: f: \tmovl\t%e[a-z]+, g\(%rip\)
 * TEXT: f: \tmovslq\tg\(%rip\), %r[a-z]+
 */
int g;
int f(int x)
{
    g = x;
    return g + 1;
}
