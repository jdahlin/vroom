/* [over.match.funcs]/4 and [over.match.best]/2.4: operator() of two bases
   brought in by using-declarations, one a plain function and one a member
   template, the plain one is the better match (absl::Overload); and
   [dcl.type.class.deduct]: a generic lambda among the arguments of a
   deduced class is one closure for the deduction and the initialization. */
struct A {
    int operator()(int) { return 1; }
};
struct B {
    template <class T> int operator()(const T &) { return 2; }
};
struct O : A, B {
    using A::operator();
    using B::operator();
};

template <class... T> struct Overload : T... {
    using T::operator()...;
    constexpr explicit Overload(T... ts) : T(static_cast<T &&>(ts))... {}
};
template <class... T> Overload(T...) -> Overload<T...>;

int main()
{
    O o;
    if (o(4) != 1)
        return 1;
    if (o(4.5) != 2)
        return 2;
    /* (the call of f through the using-declarations of closure types is
       refused for now: unsupported) */
    auto f = Overload([](int) { return 3; }, []<typename T>(const T &) { return 4; });
    (void)f;
    return 0;
}
