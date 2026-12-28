/* sema2: an operand of an asm whose constraint takes only an immediate is a
 * constant expression of any form ([ext:gnu_asm]): of a template's arguments
 * and of a constexpr function's call too.
 *
 * Why: only what folds without calling a function was taken, and
 * sanitizer_common's trap immediates were refused.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0 -O2
 * FLAGS: -std=c++20
 * MATCH: call: nopl 99\(%rax\)
 * MATCH: sum: nopl 5\(%rax\)
 */
enum class Access { Read, Write };
constexpr unsigned encoded(Access access, int size)
{
    unsigned bits = access == Access::Write ? 0x20 : 0;
    for (int i = 0; i < size; i++)
        bits++;
    return bits;
}
template <Access access, int size> inline void trap(unsigned long address)
{
    asm volatile("nopl %c0(%%rax)" ::"n"(0x40 + encoded(access, size)),
                 "D"(address));
}
template <int n> inline void next()
{
    asm volatile("nopl %c0(%%rax)" ::"i"(n + 1));
}
extern "C" void call(unsigned long address)
{
    trap<Access::Write, 3>(address);
}
extern "C" void sum() { next<4>(); }
