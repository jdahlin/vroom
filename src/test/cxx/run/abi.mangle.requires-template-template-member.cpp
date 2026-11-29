// [abi:expressions] <unresolved-name>: sr <template-param> <template-args>
// <base-unresolved-name> for TT<args>::name in a requires-clause, TT a
// template template parameter, and cl ... E for a call of it
// (v8::base::internal::DstRangeRelationToSrcRange).
template <class T> struct Limits {
    static constexpr bool known = true;
    static constexpr T lowest() { return 0; }
    static constexpr T max() { return 1; }
};
template <class T> inline constexpr bool arithmetic = true;

template <class Dst, template <class> class Bounds = Limits, class Src>
    requires(arithmetic<Src> && arithmetic<Dst> &&
             Bounds<Dst>::lowest() < Bounds<Dst>::max())
int range(Src v)
{
    return static_cast<int>(v);
}

template <class Dst, template <class> class Bounds = Limits, class Src>
    requires(Bounds<Dst>::known && Limits<Src>::max() == 1)
int known(Src v)
{
    return static_cast<int>(v);
}

int main()
{
    return range<int>(1L) + range<long, Limits>(2) + known<int>(3L) - 6;
}
