// [abi:mangle.template-arg]: a placeholder's parameter as the argument of a
// parameter of class type, in the return type: X T_ E
struct Range {
    int lo, hi;
};
constexpr Range all{1, 2};
template <Range R, class V> struct Len {
    V v;
};
template <Range R, class V> struct Raw {
    V v;
};
template <auto R, class V, class... Rest>
Len<R, V> canonicalize(const Raw<R, V> &a, Rest &&...)
{
    return {a.v};
}
int f() { return canonicalize(Raw<all, int>{0}, 1).v; }
// MANGLE: _Z12canonicalizeITnDaXtl5RangeLi1ELi2EEEiJiEE3LenIXT_ET0_ERK3RawIXT_ES2_EDpOT1_
