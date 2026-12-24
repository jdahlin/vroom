/* A function that ends in a tail call through a pointer has no frame, no
 * second copy of the pointer and nothing behind its jump.
 *
 * Why: every stage of Skia's raster pipeline is such a function, a few
 * instructions of work each; the frame, two moves and a dead epilogue were
 * half of what a stage ran.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: next: jmpq\s+\*%rax
 * NO-MATCH: next: %rsp|%rbp|%r11|ret
 * MATCH: one_slot: jmpq\s+\*%rax
 * NO-MATCH: one_slot: %rsp|%rbp|ret|jne
 *
 * A callee-saved register is restored before the jump.
 * MATCH: after_call: popq|movq\s+-?\d+\(%rsp\), %r|movq\s+-?\d*\(%rsp\), %rbx
 * MATCH: after_call: jmpq\s+\*%rax
 *
 * Never: another path returns, so the epilogue at the end stays.
 * MATCH: sometimes: retq
 * MATCH: sometimes: jmpq\s+\*%rax
 */
struct Stage;
using Next = void (*)(Stage *, long, long);
struct Stage {
    Next next;
    int *slot;
};
extern "C" {
void other();
void next(Stage *s, long x, long y)
{
    s++;
    [[clang::musttail]] return s->next(s, x, y);
}
void one_slot(Stage *s, long x, long y)
{
    int *p = s->slot, *end = p + 1;
    do {
        *p += p[1];
        p++;
    } while (p != end);
    s++;
    [[clang::musttail]] return s->next(s, x, y);
}
void after_call(Stage *s, long x, long y)
{
    other();
    s++;
    [[clang::musttail]] return s->next(s, x, y);
}
void sometimes(Stage *s, long x, long y)
{
    if (x == y)
        return;
    s++;
    [[clang::musttail]] return s->next(s, x, y);
}
}
