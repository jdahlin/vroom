/* cxx-run-flags: -Wno-parentheses */
/* [expr.prim.fold] against [temp.names]/3: in libc++'s
   requires(_And<is_copy_assignable<const _Tp>...>::value), the '>' that
   closes a template argument list right before '...' is no fold-operator,
   so the parentheses hold a primary-expression, not a fold-expression. */
template <class... C> struct all {
    static constexpr bool value = (C::value && ...);
};
template <class T> struct is_small {
    static constexpr bool value = sizeof(T) <= 8;
};
template <class... T> struct box {
    static constexpr bool small = (all<is_small<const T>...>::value);
    static constexpr bool nested = (all<all<is_small<T>>...>::value);
};
/* a pack expansion op ... inside a template argument list is no fold:
   libc++'s requires(!A<...> && is_invocable_v<const T&, _Args && ...>) */
template <class... A> struct count_refs {
    static constexpr int value = sizeof...(A);
};
template <class... A> struct calls {
    static constexpr bool ok = (count_refs<A && ...>::value == sizeof...(A));
};
static_assert(calls<int, char>::ok);
/* a real fold still is one, also after a template-id */
template <class... T> constexpr int sum(T... t) { return (t + ...); }
template <class... T> constexpr bool less(T... t) { return (t < ...); }
static_assert(less(1, 2) && !less(2, 1));
template <class... T> constexpr int sizes() { return (is_small<T>::value + ...); }
int main()
{
    if (!box<int, char>::small || box<int, char[16]>::small)
        return 1;
    if (!box<char>::nested)
        return 2;
    return sum(1, 2) + sizes<int, char>() - 5;
}
