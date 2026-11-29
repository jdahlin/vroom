// [abi:expressions] in a member template's requires-clause: a static member
// of the enclosing class template is L_Z of the templated class's (without
// template-args), a member typedef A's A::name is sr <source-name> E
// <source-name> (v8::base::internal::NarrowingRange::Adjust).
template <class T> struct Limits {
    static constexpr int digits = 8;
};
template <class T> inline constexpr bool integral = true;
template <class A, class B> inline constexpr bool same = __is_same(A, B);

namespace N
{
template <class Dst, class Src> struct Narrow {
    using DstLimits = Limits<Dst>;
    static constexpr int kShift = 0;
    template <class T>
        requires(same<T, Dst> &&
                 ((integral<T> && kShift < DstLimits::digits) ||
                  (integral<T> && kShift == 0)))
    static T Adjust(T value)
    {
        return value;
    }
};
struct Plain {
    static constexpr int k = 0;
    template <class T>
        requires(sizeof(T) > k)
    static T Adjust(T value)
    {
        return value;
    }
};
} // namespace N

int main()
{
    return N::Narrow<int, long>::Adjust(1) + N::Plain::Adjust(2) - 3;
}
