/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_zero_length_array] [impl.clang]: an array of no elements in a specialization's member, friend or alias
   is the extension; in what overload resolution substitutes it is a deduction failure */
template <class T, unsigned long N> struct Span {
    T *at = nullptr;
    constexpr Span() {}
    constexpr explicit Span(T (&from)[N]) : at(from) {}
    int count(T (*)[N]) { return 1; }
    template <class U> int other(U (&)[N]) { return 2; }
    friend int befriended(Span, T (*)[N]) { return 3; }
};
template <class T, int N> using Array = T[N];
template <class T, int N> int chosen(T (*)[N]);
template <class T, int N> char chosen(...);
static_assert(sizeof(chosen<int, 0>(nullptr)) == 1);
static_assert(sizeof(chosen<int, 1>(nullptr)) == sizeof(int));
template <class T, int N> int aliased(Array<T, N> *);
template <class T, int N> char aliased(...);
static_assert(sizeof(aliased<int, 0>(nullptr)) == 1);
int main()
{
    constexpr Span<const unsigned char, 0> empty;
    Span<int, 0> some;
    Array<int, 0> *none = nullptr;
    if (empty.at || some.count(nullptr) != 1 || befriended(some, none) != 3)
        return 1;
    int three[3] = {1, 2, 3};
    return Span<int, 3>(three).at[2] != 3;
}
