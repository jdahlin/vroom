/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]/7, [temp.deduct]/8: an explicit-specifier that expands a
   pack of the class together with one of the constructor template is
   evaluated when both are known */
template <class A, class B> struct Same {
    static constexpr bool value = false;
};
template <class A> struct Same<A, A> {
    static constexpr bool value = true;
};
template <class... X> struct All {
    static constexpr bool value = (X::value && ...);
};
template <class... T> struct Tuple {
    int size;
    template <class... U>
    explicit(!All<Same<U, T>...>::value) Tuple(U...) : size(sizeof...(U)) {}
};

template <class To, class A, class B>
constexpr bool implicit = requires(void (*take)(To)) { take({A(), B()}); };

static_assert(implicit<Tuple<int, long>, int, long>);
static_assert(!implicit<Tuple<int, long>, long, long>);
static_assert(!implicit<Tuple<char, char>, int, int>);

int main()
{
    Tuple<int, long> matching = {1, 2L};
    Tuple<int, long> converted(1L, 2);
    return matching.size + converted.size - 4;
}
