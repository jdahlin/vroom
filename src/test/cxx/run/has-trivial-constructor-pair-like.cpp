/* [ext:clang_type_traits] __has_trivial_constructor of a class with
   constructor templates: a user-provided default constructor makes it false
   (std::pair<A, B>, which libstdc++'s std::stable_sort asks through
   __uninitialized_construct_buf), even beside defaulted copy and move
   members; X() = default beside a template is true.  The answers are
   clang's. */
template <int N> struct V {
    static const int value = N;
};
template <class A, class B> struct PairLike {
    A first;
    B second;
    constexpr PairLike() : first(), second() {}
    template <class U, class W> constexpr PairLike(U &&a, W &&b) : first(a), second(b) {}
    PairLike(const PairLike &) = default;
    PairLike(PairLike &&) = default;
};
struct Defaulted {
    Defaulted() = default;
    template <class U> Defaulted(U) {}
    int x;
};
struct Provided {
    Provided() {}
    template <class U> Provided(U) {}
    int x;
};
V<__has_trivial_constructor(PairLike<int, unsigned>)> pair_like;
V<__has_trivial_constructor(Defaulted)> defaulted;
V<__has_trivial_constructor(Provided)> provided;
int main()
{
    if (pair_like.value != 0)
        return 1;
    if (defaulted.value != 1)
        return 2;
    if (provided.value != 0)
        return 3;
    return 0;
}
