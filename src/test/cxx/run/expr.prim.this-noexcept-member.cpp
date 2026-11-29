/* [expr.prim.this]/2, [expr.ref]/4: this and a member access of the class
   being defined, in a member's noexcept-specifier and trailing return
   type */
struct S {
    int x;
    void f() noexcept(noexcept(this->x)) {}
    void g() noexcept(noexcept((*this).x = 1)) {}
    auto h() -> decltype(this->x) { return x; }
    auto i() const -> decltype((this->x)) { return x; }
    auto j() -> decltype((*this).x) { return x; }
    void k() noexcept(noexcept(this->x));
};
void S::k() noexcept(noexcept(this->x)) {}
template <class T> struct W {
    T x;
    void f() noexcept(noexcept(this->x)) {}
};
int main()
{
    S s{3};
    W<int> w{1};
    static_assert(noexcept(s.f()) && noexcept(s.g()) && noexcept(s.k()));
    static_assert(noexcept(w.f()));
    s.f();
    s.k();
    return s.h() + s.i() + s.j() - 9;
}
