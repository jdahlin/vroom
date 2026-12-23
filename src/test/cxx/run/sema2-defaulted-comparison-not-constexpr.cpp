/* cxx-run-flags: -std=c++20 -fsema2 */
/* [impl.clang]: a defaulted comparison declared constexpr may convert its operands by a function that is not (v8::base::Flags of a std::atomic); the other instances stay constant expressions */
struct Atomic {
    int v;
    operator int() const
    {
        return v;
    }
};
template <class T> struct Flags {
    T mask;
    constexpr bool operator==(const Flags &) const = default;
    constexpr bool operator!=(const Flags &) const = default;
};
struct Plain {
    Atomic a;
    constexpr bool operator==(const Plain &) const = default;
};
static_assert(Flags<int>{1} == Flags<int>{1} && Flags<int>{1} != Flags<int>{2});
int main()
{
    Flags<Atomic> a{{1}}, b{{1}}, c{{2}};
    return !(a == b && a != c && Plain{{3}} == Plain{{3}});
}
