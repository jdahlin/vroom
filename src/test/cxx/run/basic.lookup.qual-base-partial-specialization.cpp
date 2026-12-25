/* cxx-run-flags: -std=c++20 */
// [temp.class.spec.match]: the base is a specialization a partial one matches,
// whose members the primary template does not have
template <int R = 1, class V = float> struct Length {
};
struct Auto {
};
template <class N, class... Ks> struct OrKeyword;
template <auto R, class... Ks> struct OrKeyword<Length<R, float>, Ks...> {
    using Base = OrKeyword<Length<R, float>, Ks...>;
    using Number = int;
    OrKeyword(int v) : held(v) {}
    int held;
};
struct Item {
    struct Offset : OrKeyword<Length<>, Auto> {
        using Base::Base;
        using Number = Base::Number;
        Number twice() const { return 2 * Base::held; }
    };
    Offset offset;
};
int main()
{
    Item i{Item::Offset(3)};
    return i.offset.twice() != 6;
}
