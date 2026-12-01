// [meta.rel]/5, [temp.inst]/2: __is_base_of on a class template
// specialization named before its template is defined (an alias), evaluated
// while a partial specialization is matched: the specialization is defined
// for the trait (V8's v_traits<T, enable_if_t<is_base_of_v<InternalTag, T>>>
// on Union<...>, named in globals.h before union.h defines Union).

template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;

template <class... T> class Union;
using Primitive = Union<int, char>;
struct Tag {};
struct TaggedThing : Tag {};

template <class T, class = void> struct traits {
    static constexpr int value = 1;
};
template <class T> struct traits<T, enable_if_t<__is_base_of(Tag, T)>> {
    static constexpr int value = 2;
};

template <class... T> class Union {};

int main()
{
    if (traits<Primitive>::value != 1)
        return 1;
    if (traits<TaggedThing>::value != 2)
        return 2;
    return 0;
}
