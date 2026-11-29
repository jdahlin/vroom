/* [temp.class]: a class template declared with libc++'s _LIBCPP_HIDE_FROM_ABI
   (visibility hidden, exclude_from_explicit_instantiation, abi_tag) before
   its definition, which carries the same attributes ([dcl.attr.grammar]);
   <__pstl/backends/statpart/basis.h> */
#define HIDE                                                                   \
    __attribute__((__visibility__("hidden")))                                  \
    __attribute__((__exclude_from_explicit_instantiation__))                   \
    __attribute__((__abi_tag__("ne210000")))
template <class I> struct HIDE partres;
template <class I> struct HIDE range {
    I first;
    I last;
};
template <class I> struct HIDE partres {
    range<I> r;
    int n;
};
int main()
{
    partres<int> p{{1, 2}, 3};
    return p.r.first + p.r.last + p.n - 6;
}
