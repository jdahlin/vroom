//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* cxx-run-flags: -std=c++20 */
/* [ext:clang_atomic]: a constant object's _Atomic members read as values of
   their types: sign, format and width */
extern "C" int printf(const char *, ...);
struct T {
    _Atomic(int) i; _Atomic(short) s; _Atomic(bool) b; _Atomic(signed char) c; _Atomic(float) f; _Atomic(double) d;
    _Atomic(long double) l; _Atomic(__int128) w; _Atomic(_Float16) h; _Atomic(const char *) p;
    constexpr T(int x) : i(x), s(x), b(x), c(x), f(x + 0.5f), d(x), l(x), w(x), h(x), p("text") {}
};
constexpr T t{-3};
constexpr _Atomic(float) g = 2.5f;
constexpr _Atomic(short) n = -2;
constexpr int i = t.i, s = t.s, b = t.b, c = t.c;
constexpr long wide = t.i, w = t.w;
constexpr double f = t.f, d = t.d, l = t.l, h = t.h;
constexpr const char *p = t.p;
constexpr float g2 = g * 2;
constexpr long n2 = n;
static_assert(t.i < 0 && t.s == -3 && t.f == -2.5f && t.w < 0);
int main()
{
    printf("%d %d %d %d %ld %ld\n", i, s, b, c, wide, w);
    printf("%g %g %g %g %s %g %ld\n", f, d, l, h, p, g2, n2);
    T r(-3);
    printf("%d %d %d %g %g %g\n", r.i < 0, r.s == t.s, r.c == t.c, (double)r.f, (double)t.f, (double)t.h);
}
