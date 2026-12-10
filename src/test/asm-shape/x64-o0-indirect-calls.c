/* -O0: t->activate(t)->value(t) as clang: each indirect callee loaded before its arguments (no
 * argument kept across the inner call), called through its own register (callq *%rax, not
 * through r11), and the char it returns stored as it came back (no movsbq before the movb).
 *
 * Why: llvm-test-suite Shootout methcall (1.11 of clang's instructions).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: loop: \tmovq\t16\(%rax\), %rax\n\tmovq\t-\d+\(%rbp\), %rdi\n\tcallq\t\*%rax\n
 * TEXT: loop: \tcallq\t\*%rax\n\tmovb\t%al, -\d+\(%rbp\)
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
