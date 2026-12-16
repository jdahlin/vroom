/* cxx-run-flags: -std=c++11 */
/* [except.spec]/2: before C++17 noexcept is no part of the type: a noexcept delegating constructor still cannot
   throw, so its body's calls need no landing pad (libstdc++'s _Bvector_impl_data) */
struct D {
    int a;
    D() : a(1) {}
    D(const D &o) = default;
    void reset() { a = 0; }
    D(D &&x) noexcept : D(x) { x.reset(); }
};
struct Impl : D {
    Impl(Impl &&x) noexcept : D(static_cast<D &&>(x)) {}
    Impl() {}
};
struct B { Impl i; B() {} B(B &&) = default; };
int main() { B a; B b(static_cast<B &&>(a)); return b.i.a == 1 && a.i.a == 0 ? 0 : 1; }
