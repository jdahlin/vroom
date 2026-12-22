/* A variadic function on arm64 saves its argument registers, and va_start fills in the
 * AAPCS64 list (__stack, __gr_top, __vr_top, __gr_offs, __vr_offs).
 *
 * Why: the arm64 lowering asked the C type of the symbol whether the function is variadic,
 * which sema2's symbols do not carry, and sema2 lowered the list, an object of class type
 * given by reference, as a value: an internal error.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * TEXT: _Z3sumiz: \tstr\tx7, \[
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
