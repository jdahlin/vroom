/* -g: a call that saves registers itself has them for its own use while it runs, so a variable is in none of them from
 * in front of it until they are loaded back.
 *
 * Why: seen from `under`, a debugger printed what `under` had put in %rdi as `over`'s alpha.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * FLAGS: -g
 * MATCH: over: \n\.Ldbg_v[0-9_]+:\n(\t\.[^\n]*\n)*\tsubq\t\$40, %rsp\n
 * MATCH: over: \taddq\t\$40, %rsp\n(\t\.[^\n]*\n)*\.Ldbg_v[0-9_]+:\n
 */
__attribute__((noinline)) long under(long x)
{
    __asm__ volatile("movl $-1, %%edi" : : : "rdi", "memory");
    return x + 1;
}
__attribute__((noinline)) double over(long alpha, long beta, double gamma)
{
    if (__builtin_expect(alpha > 3, 0))
        beta += under(alpha);
    return gamma + (double)(alpha * beta);
}
