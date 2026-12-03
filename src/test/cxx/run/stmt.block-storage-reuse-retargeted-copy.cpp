/* [basic.stc.auto]/1: x's block ends before d's begins, so the walker gives
   d x's storage.  VIR's aggregate-copy then writes t's fields straight into
   d, while x is still being read.  Over the colouring's slot limit (the PAD
   blocks) every slot sits at its walker offset, so d must get storage of its
   own or x is overwritten (V8's VisitNode<PROPAGATE>: 333 instead of 312). */
struct S { long a, b, c; };
__attribute__((noinline)) S make(long v) { return S{v, v + 1, v + 2}; }
__attribute__((noinline)) long check(S d) { return d.a * 100 + d.b * 10 + d.c; }
__attribute__((noinline)) void keep(const void *) {}
#define PAD1 { long p[1] = {0}; keep(p); }
#define PAD8 PAD1 PAD1 PAD1 PAD1 PAD1 PAD1 PAD1 PAD1
#define PAD64 PAD8 PAD8 PAD8 PAD8 PAD8 PAD8 PAD8 PAD8
#define PAD512 PAD64 PAD64 PAD64 PAD64 PAD64 PAD64 PAD64 PAD64
__attribute__((noinline)) long f(long v)
{
    PAD512 PAD512 PAD64
    long r;
    S t;
    {
        S x = make(v);
        t.a = x.c;
        t.b = x.a;
        t.c = x.b;
    }
    {
        S d = t;
        S e = d;
        r = check(e);
    }
    return r;
}
int main() { long r = f(1); printf("%ld\n", r); return r != 312; }
