/* cxx-run-flags: -std=c++20 */
/* [temp.names]/2.3 as clang has it: `To<B>(x)` finds the template of x's namespace, though a member function that is no
   template, or a block's declaration, has the name */
namespace n
{
struct A {
};
struct B : A {
    int k = 0;
};
template <class T> const T *To(const A *a)
{
    return static_cast<const T *>(a);
}
struct Scope {
    const B *from;
    const A *to;
    const A *To() const { return to; }
    explicit Scope(const A *x) : from(x ? To<B>(x) : nullptr), to(x) {}
    int body(const A *x) { return To<B>(x)->k; }
    int captured(const A *x)
    {
        return [&] { return To<B>(x)->k + 1; }();
    }
};
int block(const A *x)
{
    void To();
    return To<B>(x)->k + 2;
}
template <class X> struct Waits {
    void To();
    int f(const X *x) { return To<B>(x)->k + 3; }
    template <class Y> int g(const A *x) { return To<Y>(x)->k + 4; }
};
} // namespace n
int main()
{
    n::B b;
    b.k = 10;
    n::Scope scope(&b);
    if (scope.from != &b || scope.To() != &b)
        return 1;
    if (scope.body(&b) != 10 || scope.captured(&b) != 11 || n::block(&b) != 12)
        return 2;
    return n::Waits<n::A>().f(&b) != 13 || n::Waits<int>().g<n::B>(&b) != 14;
}
