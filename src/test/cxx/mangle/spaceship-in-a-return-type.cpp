// [abi:expressions] a <=> expression (ss) in the return type of an operator template (boost array's operator<=>)
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
}
template <class T, decltype(sizeof 0) N> struct A { T elems[N]; };
template <class T, decltype(sizeof 0) N>
constexpr auto operator<=>(const A<T, N> &x, const A<T, N> &y) -> decltype(x.elems[0] <=> y.elems[0])
{
    return x.elems[0] <=> y.elems[0];
}
int main()
{
    A<int, 2> a{{1, 2}}, b{{1, 3}};
    auto r = a <=> b;
    return r.v < 0 ? 0 : 1;
}

// MANGLE: _ZssIiLm2EEDTssixdtfp_5elemsLi0Eixdtfp0_5elemsLi0EERK1AIT_XT0_EES5_
