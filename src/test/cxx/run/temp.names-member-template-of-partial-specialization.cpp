// A member template of a partial specialization, named through C<args>::
// where the primary template is only declared ([temp.names]/2,
// [temp.spec.partial.match]): V8's turboshaft/index.h.
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <class... T> struct Union {};
template <class T> constexpr bool is_union_v = false;
template <class... T> constexpr bool is_union_v<Union<T...>> = true;
struct O {};
struct S {};

template <class T, class = void> struct traits;
template <class T>
struct traits<T, typename enable_if<!is_union_v<T>>::type> {
    template <class U> struct from { static constexpr int value = 1; };
};
template <class T, class... Ts> struct traits<Union<T, Ts...>> {
    template <class U> struct from { static constexpr int value = 2; };
};
template <class T, class = void> struct ptr;
template <class T> struct ptr<T *, void> {
    template <class U> struct from { static constexpr int value = 3; };
};

static_assert(traits<O>::from<S>::value == 1);
static_assert(traits<Union<O, S>>::from<O>::value == 2);
static_assert(ptr<int *>::from<int>::value == 3);

int main()
{
    return traits<O>::from<S>::value + traits<Union<O, S>>::from<O>::value +
           ptr<int *>::from<int>::value - 6;
}
