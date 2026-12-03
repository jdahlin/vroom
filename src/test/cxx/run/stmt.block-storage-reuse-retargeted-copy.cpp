/* [basic.stc.auto]/1: x's block ends before d's, so the walker gives d x's
   storage, and aggregate-copy writes t's fields straight into d while x is
   still read.  Past the slot colouring's limit (the P blocks) slots sit at
   their walker offsets, so d needs storage of its own. */
struct S { long a, b, c; };
__attribute__((noinline)) S make() { return S{1, 2, 3}; }
__attribute__((noinline)) long get(S s) { return s.c; }
__attribute__((noinline)) void keep(void *) {}
#define P1 { int p; keep(&p); }
#define P4 P1 P1 P1 P1
#define P16 P4 P4 P4 P4
#define P256 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16 P16
int main()
{
    P256 P256 P256 P256 P4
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
