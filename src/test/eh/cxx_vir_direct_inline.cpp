// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _Z6scopedPii
// eh-prebuilt: _Z5plainPii
// inlining on VIR: exceptions through a copy at an invoke, a callee with
// cleanups of its own, records passed in memory and returned in registers,
// divisions by powers of two
extern "C" int printf(const char *, ...);
__attribute__((noinline)) void thr(int x) { if (x > 5) throw x; }
template <class T> const T &mn(const T &a, const T &b) { return b < a ? b : a; }
struct Big { long a, b, c; };
static inline long sum(Big x) { x.a++; return x.a + x.b + x.c; }
struct P { long a, b; };
static inline P pair(long a) { return {a, a * 2}; }
struct D { int *p; ~D() { ++*p; } };
/* throws through its copy: no cleanups of its own */
static inline int pass(int i) { thr(i); thr(i - 1); return i * 2; }
/* cleanups of its own: a call at an invoke */
static inline int own(int *n, int i) { D d{n}; thr(i); return i; }
static inline int sw(int i) { switch (i) { case 0: return 5; case 1: return 7; case 2: return 11; case 3: return 13; case 4: return 17; case 5: return 19; case 6: return 23; default: return 1; } }
int scoped(int *drops, int i)
{
    D d{drops};
    int s = pass(i);
    s += own(drops, i);
    for (int k = 0; k < i; k++) s += mn(k, 3) + sw(k);
    return s;
}
int plain(int *drops, int i) { return own(drops, i) + pass(i); }
long records(long k) { Big g{k, 2, 3}; long l = sum(g); P p = pair(k); return l * 1000 + g.a * 100 + p.a + p.b; }
__attribute__((noinline)) int quotients(int x)
{
    return x / 2 + x % 2 * 10 + x / 16 * 100 + x % 16 * 1000;
}
int main()
{
    int s = 0, drops = 0;
    for (int i = 2; i < 9; i++) {
        try { s += scoped(&drops, i); } catch (int v) { s += v * 10000; }
        try { s += plain(&drops, i); } catch (int v) { s += v * 100000; }
    }
    for (int x = -40; x < 40; x += 7)
        s += quotients(x);
    long r = records(7);
    printf("%d %ld %d\n", s, r, drops);
    return !(s == 2308118 && r == 13721 && drops == 18);
}
