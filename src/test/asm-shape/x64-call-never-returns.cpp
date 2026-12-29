/* A call of a function whose body never returns, though nobody declared it so, ends its block: what is behind it is not
 * made.
 *
 * Why: V8's TypedElementsAccessor<...>::FromScalar is UNREACHABLE() for the types that a kind of element does not have.
 * Its callers had loops and tables behind 180 such calls.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * COUNT: pick: \t(call|jmp)q?\t_Z: 2
 * NO-MATCH: pick: xorl\t%eax, %eax\n.*_ZL5neveri
 * COUNT: loop: _Z5afteri: 0
 */
[[noreturn]] void fatal(const char *, int);
void after(int);
__attribute__((noinline)) static int never(int x)
{
    if (x > 3)
        fatal("large", x);
    fatal("small", x + 1);
}
extern "C" int loop(int k)
{
    int v = never(k);
    for (int i = 0; i < v; i++)
        after(i);
    return v;
}
extern "C" void pick(int k)
{
    if (k == 4)
        after(never(k));
    after(k);
}
