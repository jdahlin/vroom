/* [except.handle]: values computed before a throwing call and read in its handler and after
   it, many at once so that some live in callee-saved registers at -O2: the landing pad keeps
   them (the unwinder restores callee-saved registers to their values at the call), and the
   handler sees each one's value. */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols (GCC_except_table, DW.ref.__gxx_personality_v0) */
extern "C" int printf(const char *, ...);

__attribute__((noinline)) static void work(int k)
{
    if (k & 1)
        throw k;
}

__attribute__((noinline)) static int keep(int x)
{
    int a = x * 3 + 1, b = x * 5 + 2, c = x * 7 + 3, d = x * 11 + 4, e = x * 13 + 5;
    int caught = 0;
    try {
        work(x);
    } catch (int v) {
        caught = v + a + b + c + d + e;
    }
    return caught * 2 + a + b + c + d + e;
}

int main()
{
    printf("%d %d\n", keep(1), keep(2));
    return 0;
}
