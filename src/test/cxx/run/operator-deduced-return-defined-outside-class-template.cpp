/* cxx-run-flags: -std=c++20 */
/* [dcl.spec.auto]/12, [temp.inst]/4: an operator function of a class
   template whose placeholder return type is deduced from a definition
   outside the class is instantiated where it is used, as a named member
   function is (llvm/Frontend/OpenMP/OMP.h's EnumSetIterator::operator++) */
template <typename T, int N> struct Set;
namespace detail {
template <typename T, int N> struct Iter {
    constexpr Iter(const Set<T, N> &s, int at) : s(s), at(at) {}
    constexpr T operator*() const;
    constexpr auto &operator++();
    constexpr auto operator+=(int n);
    constexpr bool operator!=(const Iter &o) const { return at != o.at; }
    const Set<T, N> &s;
    int at;
};
} // namespace detail
template <typename T, int N> struct Set {
    int bits;
    constexpr detail::Iter<T, N> begin() const { return {*this, 0}; }
    constexpr detail::Iter<T, N> end() const { return {*this, N}; }
};
namespace detail {
template <typename T, int N> constexpr T Iter<T, N>::operator*() const
{
    return static_cast<T>(at + s.bits);
}
template <typename T, int N> constexpr auto &Iter<T, N>::operator++()
{
    ++at;
    return *this;
}
template <typename T, int N> constexpr auto Iter<T, N>::operator+=(int n)
{
    at += n;
    return at;
}
} // namespace detail

template <typename R> constexpr int sum(R &&r)
{
    int c = 0;
    for (auto it = r.begin(), e = r.end(); it != e; ++it)
        c += *it;
    return c;
}

int main()
{
    constexpr Set<int, 4> s{0};
    static_assert(sum(s) == 6);
    Set<long, 5> t{1};
    if (sum(t) != 15)
        return 1;
    detail::Iter<long, 5> i = t.begin();
    if ((i += 3) != 3 || *++i != 5)
        return 2;
    return 0;
}
