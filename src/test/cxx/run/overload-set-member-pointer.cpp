/* [over.over]/1, [temp.deduct.call]/6: the name of an overloaded member
   function (qualified by two scopes) as an argument whose parameter is a
   pointer to member function: the cv-qualifier-seq selects, also through a
   member template call that deduces the rest from other arguments (V8's
   PinsrHelper, abseil's FindTransition) */
extern "C" int printf(const char *, ...);
struct R {};
struct O {};
namespace outer {
struct Z {
    int next(int) const { return 1; }
    int next(int) { return 2; }
    int next(long) const { return 3; }
    template <class D>
    int next(D *) const { return 4; }
};
} // namespace outer
struct Asm {
    int vp(int, R) { return 10; }
    int vp(int, O) { return 11; }
    int p(R) { return 20; }
    int p(O) { return 21; }
};
struct Base {
    template <class Op>
    using AvxFn = int (Asm::*)(int, Op);
    template <class Op>
    using NoAvxFn = int (Asm::*)(Op);
    template <class Op>
    int helper(Asm &a, AvxFn<Op> avx, NoAvxFn<Op> noavx, Op src) {
        return (a.*avx)(0, src) + (a.*noavx)(src);
    }
};
struct Derived : Base {
    int q(Asm &a, R r) { return helper(a, &Asm::vp, &Asm::p, r); }
    int q(Asm &a, O o) { return helper(a, &Asm::vp, &Asm::p, o); }
};
int call(const outer::Z &z, int (outer::Z::*f)(int) const)
{
    return (z.*f)(0);
}
int call_nc(outer::Z &z, int (outer::Z::*f)(int))
{
    return (z.*f)(0);
}
int call_long(const outer::Z &z, int (outer::Z::*f)(long) const)
{
    return (z.*f)(0);
}
int main()
{
    outer::Z z;
    Asm a;
    Derived d;
    printf("%d %d %d %d %d\n", call(z, &outer::Z::next),
           call_nc(z, &outer::Z::next), call_long(z, &outer::Z::next),
           d.q(a, R()), d.q(a, O()));
}
