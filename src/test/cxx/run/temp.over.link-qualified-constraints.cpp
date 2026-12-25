/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.over.link]/6, /7, [basic.def.odr]/13: the template-heads of a template's
// declarations are equivalent where their constraints name the same entities,
// whatever namespaces qualify them, and parameters of other names
namespace Web {
namespace Css {
template <class T> concept Keyword = sizeof(T) == 1;
template <class T, class U> concept Paired = sizeof(T) == sizeof(U);
template <class T> constexpr bool numeric = sizeof(T) > 1;
}
inline namespace Literals {
template <class T> concept Literal = true;
}
namespace Alias = Css;

template <class T> concept Numeric = Css::numeric<T>;

template <Numeric, Web::Css::Keyword...> struct Value;
template <Numeric N, Css::Keyword... Ks> struct Value;
template <Web::Numeric N, Alias::Keyword... Ks> struct Value {
    static constexpr int keywords = sizeof...(Ks);
};

template <class T, Css::Paired<T> U> struct Pair;
template <class A, ::Web::Css::Paired<A> B> struct Pair {
    static constexpr int size = sizeof(A) + sizeof(B);
};

template <class T> requires Css::numeric<T> struct Range;
template <class T> requires Web::Css::numeric<T> struct Range {
    T low;
};

template <Literals::Literal T> int one(T);
template <Web::Literal T> int one(T)
{
    return 1;
}
template <Numeric T> struct Outside;

template <class T> struct Class {
    template <Css::Keyword U> int member(U);
};
}
template <Web::Numeric T> struct Web::Outside {
    static constexpr int size = sizeof(T);
};
template <class T>
template <Web::Css::Keyword U>
int Web::Class<T>::member(U)
{
    return sizeof(T);
}

int main()
{
    if (Web::Value<int, char, char>::keywords != 2 ||
        Web::Pair<int, float>::size != 8)
        return 1;
    if (Web::Range<int>{3}.low != 3 || Web::one(2) != 1)
        return 2;
    return Web::Outside<int>::size + Web::Class<short>().member('c') - 6;
}
