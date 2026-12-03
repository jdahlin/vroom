/* [basic.stc.auto]/1: x's block ends before d's, so the walker gives d x's
   storage, and aggregate-copy writes t's fields straight into d while x is
   still read.  Past the slot colouring's limit (pad: 1100 inlined locals) slots sit at
   their walker offsets, so d needs storage of its own. */
struct S { long a, b, c; };
__attribute__((noinline)) S make() { return S{1, 2, 3}; }
__attribute__((noinline)) long get(S s) { return s.c; }
__attribute__((noinline)) void keep(void *) {}
__attribute__((always_inline)) inline void pad(int)
{
    int p;
    keep(&p);
}
template <class T, T... I> struct seq {};
template <int... I> __attribute__((always_inline)) inline void pads(seq<int, I...>)
{
    (pad(I), ...);
}
int main()
{
    pads(__make_integer_seq<seq, int, 1100>());
    S t;
    {
        S x = make();
        t.a = x.c;
        t.c = x.a;
    }
    {
        S d = t;
        S e = d;
        return get(e) != 1;
    }
}
