/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.dep]/3: unqualified lookup does not examine a dependent base: a
   call that only it declares the function of is ill-formed, for that reason */
void other(int *, int *);

template <typename T> struct Base {
    void member(T);
    void other(T);
    template <typename U> static void generic(U);
};

template <typename T> struct Derived : Base<T> {
    void calls(T a)
    {
        member(a);
        other(a); /* ::other alone is found */
        generic<T>(a);
        this->member(a);
    }
    /* [temp.res]/5, [impl.clang]: typename may be left out of the type a
       builtin takes */
    static constexpr bool same = __is_same(T::X, T::X);
    static constexpr int offset = __builtin_offsetof(T::X, a);
    using Plain = __remove_cv(T::X);
    _Atomic(T::X) *atomic;
};

struct Argument {
    struct X {
        int b, a;
    };
};
template struct Derived<Argument>;
static_assert(Derived<Argument>::same && Derived<Argument>::offset == 4);
