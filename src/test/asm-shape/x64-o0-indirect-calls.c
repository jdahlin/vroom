/* -O0: t->activate(t)->value(t): each indirect callee read from memory by its call (clang loads it
 * into a register first), no argument kept across the inner call, nothing through r11, and the char it returns stored as it came back (no movsbq before the movb).
 *
 * Why: llvm-test-suite Shootout methcall (1.11 of clang's instructions).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: loop: \tmovq\t-\d+\(%rbp\), %rdi\n\tcallq\t\*16\(%rax\)\n
 * TEXT: loop: \tcallq\t\*8\(%rax\)\n\tmovb\t%al, -\d+\(%rbp\)
 * NO-TEXT: loop: %r11
 * NO-TEXT: loop: \tmovsbq\t%al
 */
typedef struct Toggle {
    char state;
    char (*value)(struct Toggle *);
    struct Toggle *(*activate)(struct Toggle *);
} Toggle;

char loop(Toggle *t, int n)
{
    char val = 1;
    for (int i = 0; i < n; i++)
        val = t->activate(t)->value(t);
    return val;
}
