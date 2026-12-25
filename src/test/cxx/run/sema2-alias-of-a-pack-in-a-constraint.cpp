/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.constr.atomic]/3: a constraint names an alias template with an expansion among its arguments (libc++ tuple, C++23) */
struct True {
    static constexpr bool value = true;
};
struct False {
    static constexpr bool value = false;
};
template <bool B> struct If {};
template <> struct If<true> {
    using type = int;
};
template <bool B> using enable = typename If<B>::type;
template <class...> using to_true = True;
template <class... P> to_true<enable<P::value>...> all_of(int);
template <class...> False all_of(...);
template <class... P> using And = decltype(all_of<P...>(0));
template <class T> struct Small {
    static constexpr bool value = sizeof(T) <= 4;
};
template <int N> struct Is {
    static constexpr int number = N;
};
template <class... T> struct Tuple {
    Is<1> f(int) const
        requires(And<Small<T>...>::value);
    Is<2> f(long) const;
    template <class U>
        requires(And<Small<U>, Small<T>...>::value)
    Is<3> g(U) const;
    template <class U> Is<4> g(U) const;
};
/* (unevaluated: clang's symbols of f and g name the alias, vcc's what it
   stands for, doc/PLAN-sema2-migration.md) */
int main()
{
    Tuple<bool, int> a;
    Tuple<bool, double> b;
    return decltype(a.f(1))::number * 1000 + decltype(b.f(1))::number * 100 +
           decltype(a.g(1))::number * 10 + decltype(b.g(1))::number - 1234;
}
