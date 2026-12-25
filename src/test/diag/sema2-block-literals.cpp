/* diag-vxx-flags: -std=c++20 -fsema2 -fblocks */
/* [ext:clang_blocks]: a block literal is analysed as a lambda-expression that
   captures by copy, and converts to nothing but its own block pointer type */
struct A { int v; void m(); int x; };
void g(void (^)(int));

int f(int p, A a)
{
    int l = 1;
    void (^b)() = ^{ int k = l + p; };
    b();
    int (^c)(int, int) = ^(int x, int y) { return x + y + l; };
    c(1);
    double d = ^{ return 1.5; }();
    g(^(int q) { q++; });
    g(^(long q) {});
    auto z = ^(A q) { return q; };
    z(a).v = 2;
    ^{ l = 2; }();
    ^{ return undef; }();
    int (^bad)() = ^{ return "x"; };
    constexpr int ce = ^{ return 1; }();
    ^{ [=] { return l; }(); break; }();
    using T = decltype(^{ return 1; });
    static_assert(__is_same(T, int (^)()));
    static_assert(sizeof(T) == 8);
    return ^{ if (l) return 1; return 2; }();
}
void A::m() { ^{ x = 1; v++; this->m(); }(); }

/* in a template, each instantiation's */
template <class T> T t(T v)
{
    T l = v;
    auto b = ^(T q) { return q + l; };
    return b(v);
}
int u = t(1);
A w = t(A{});
template <class... T> void pack(T... v)
{
    (^{ (void)v; }(), ...);
    static_assert(sizeof(^(T... q) { return sizeof...(q); }(v...)) == 8);
}
template void pack(int, char);
int global = ^{ return 3; }();
