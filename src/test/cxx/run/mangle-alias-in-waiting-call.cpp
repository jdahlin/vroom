/* [abi:mangling-type]: a member template called through an alias of its
   class, in a constructor template's parameter: std::pair's before C++20 */
//% flags -std=c++17
namespace std
{
template <bool, class T = void> struct enable_if {
};
template <class T> struct enable_if<true, T> {
    typedef T type;
};
} // namespace std
template <class A, class B> struct Check {
    template <class U, class V> static constexpr bool ok()
    {
        return sizeof(U) == sizeof(A) && sizeof(V) == sizeof(B);
    }
};
template <class A, class B> struct Pair {
    using Checks = Check<A, B>;
    A first;
    B second;
    template <class U, class V, typename std::enable_if<Checks::template ok<U, V>(), bool>::type = true>
    constexpr Pair(U &&a, V &&b) : first(a), second(b)
    {
    }
};
int main()
{
    Pair<int, long> p(1, 2L);
    return p.first + static_cast<int>(p.second) - 3;
}
