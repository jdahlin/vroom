// MANGLE: _ZN6holderIJiEE2atILm1EEERN4slotIiXmiT_Li1EEE4typeE8size_tagIXT_EE
// [temp.over.link]/5: the expression N - 1 written first in a deduction guide, then as I - 1 in a member template
template <unsigned long N, class C> struct basic_string_of
{
    template <unsigned long M> basic_string_of(const C (&)[M]) {}
};
template <unsigned long N, class C> basic_string_of(const C (&)[N]) -> basic_string_of<N - 1, C>;

template <unsigned long N> struct size_tag {};
template <class T, unsigned long I> struct slot
{
    using type = T;
};
template <class T, unsigned long I> using slot_of = typename slot<T, I>::type;
template <class... T> struct holder
{
    int first;
    template <unsigned long I> slot_of<int, I - 1> &at(size_tag<I>) { return first; }
};
int use()
{
    holder<int> h{1};
    return h.at(size_tag<1>());
}
