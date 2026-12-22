/* A variadic function keeps the frame its va_start reads: the registers saved, the stack
 * arguments from rbp.
 *
 * Why: the x86-64 lowering asked the C type of the symbol whether the function is variadic,
 * and sema2's symbols carry no C prototype: no save area, and va_start failed.  VIR's own
 * flag says it for every front end (the C walker and sema1 set it from the same type, and
 * the verifier wants it for a va_start).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * TEXT: _Z3sumiz: \tmovups\t%xmm7, -16\(%rbp\)
 * TEXT: _Z3sumiz: \tleaq\t16\(%rbp\), %r
 */
int sum(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    int total = 0;
    for (int i = 0; i < count; i++)
        total += __builtin_va_arg(list, int);
    __builtin_va_end(list);
    return total;
}
