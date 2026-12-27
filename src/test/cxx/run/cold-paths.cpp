/* Paths that end in a trap or a call that does not return stand behind the function: what is live
   beside them, results in memory, frames that are given up in front of them, exceptions out of them,
   and compares that a branch has decided. */
/* cxx-run-flags: -fexceptions */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
struct Failed { int code; };
[[noreturn]] N void fail(int code) { throw Failed{code}; }
struct Counted { static int live; int v; Counted(int v) : v(v) { live++; } ~Counted() { live--; } };
int Counted::live = 0;
struct Big { long long a[5]; };
struct Flags { bool a, b; };
struct Span {
    const int *p; unsigned long long n;
    int operator[](unsigned long long i) const { if (i >= n) __builtin_trap(); return p[i]; }
    int at(unsigned long long i) const { if (i >= n) fail(static_cast<int>(i)); return p[i]; }
};
N int element(const Span &s, unsigned long long i) { return s[i]; }
N int checked(const Span &s, unsigned long long i) { return s.at(i); }
N int kept(const Span &s, unsigned long long i, int x) { Counted c(x); int a = s.at(i); return a * c.v + s.at(i + 1); }
N int summed(const Span &s, unsigned long long n) { int sum = 0; for (unsigned long long i = 0; i < n; i++) sum = sum * 3 + s.at(i); return sum; }
N Big big(const Span &s, unsigned long long i) { Big b = {{s.at(i), 2, 3, 4, 5}}; if (b.a[0] < 0) fail(77); b.a[4] += s.at(0); return b; }
N int value_or_fail(int x) { return x > 3 ? x * 2 : (fail(x), 0); }
N int switched(const Span &s, unsigned long long i) {
    switch (s.at(i)) { case 0: return s[i + 1]; case 1: return s[i + 1] + 5; case 2: return -s[i + 1]; case 3: return 9; case 4: return s[i + 1] ^ 3; case 5: return 1; }
    __builtin_unreachable();
}
N Flags flags(int x) { return {x > 3, (x & 1) != 0}; }
N int read_flags(int x) { Flags f = flags(x); return f.a * 10 + f.b; }
N Flags swapped(Flags f) { Flags g = {f.b, f.a}; return g; }
N int twice(unsigned a, unsigned b) { int r = 0; if (a < b) { r += a < b; r += (a <= b) * 2; r += (b > a) * 4; r += (a == b) * 8; r += ((int)a < (int)b) * 16; } else { r += (a < b) * 32; r += (a >= b) * 64; r += (a == b) * 128; } return r; }
N int with_zero(unsigned a) { return (a >= 0u) + (0u <= a) * 2 + (a < 0u) * 4 + (a > 0u) * 8 + (a <= 0u) * 16 + (0u < a) * 32; }
template <class F> void attempt(const char *name, F f) {
    try { printf("%s %d", name, f()); } catch (const Failed &x) { printf("%s failed %d", name, x.code); }
    printf(" live %d\n", Counted::live);
}
int main() {
    const int data[8] = {4, 1, 0, 5, 2, 3, -8, 7};
    const Span s = {data, 8};
    for (unsigned long long i = 0; i < 10; i++) {
        if (i < 8) printf("%d ", element(s, i));
        attempt("checked", [&] { return checked(s, i); });
        attempt("kept", [&] { return kept(s, i, 3); });
        attempt("summed", [&] { return summed(s, i); });
        attempt("big", [&] { Big b = big(s, i); return static_cast<int>(b.a[0] * 100 + b.a[4]); });
        attempt("value", [&] { return value_or_fail(static_cast<int>(i)); });
        if (i < 6) printf("switched %d\n", switched(s, i));
        const Flags g = swapped(flags(static_cast<int>(i)));
        printf("flags %d %d %d\n", read_flags(static_cast<int>(i)), g.a, g.b);
    }
    const unsigned values[] = {0, 1, 5, 0x7fffffff, 0x80000000, 0xffffffff};
    for (unsigned a : values) {
        for (unsigned b : values) printf("%d ", twice(a, b));
        printf("| %d\n", with_zero(a));
    }
}
