/* a call that may throw, inside a destructor's scope, whose result comes
   back in two registers: VIR's invoke with a `multi` result, whose `proj`s
   open the normal block, which must follow the invoke
   (Stockfish's ThreadPool::get_best_thread) */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels (.Lvcclsda, .Lvcc_personality), clang -O0 with symbols
   (GCC_except_table, DW.ref.__gxx_personality_v0) */
/* nothing throws, and the test links no C++ runtime */
extern "C" {
void __gxx_personality_v0() {}
void _Unwind_Resume() {}
}
struct Pair {
    long a, b;
};
__attribute__((noinline)) Pair make(int x)
{
    return {x, x + 1L};
}
/* (through a pointer: a call the compiler cannot see does not throw) */
Pair (*volatile maker)(int) = make;
int destroyed = 0;
struct Guard {
    ~Guard() { destroyed++; }
};
__attribute__((noinline)) long sum(int x)
{
    Guard g;
    Pair p = maker(x);
    return p.a + p.b;
}
__attribute__((noinline)) long twice(int x)
{
    Guard g;
    Pair p = maker(x);
    Guard h;
    Pair q = maker(x + 1);
    return p.a * q.b;
}
int main()
{
    if (sum(3) != 7 || destroyed != 1)
        return 1;
    if (twice(2) != 8 || destroyed != 3)
        return 2;
    return 0;
}
