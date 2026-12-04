/* [temp.arg.template]/1: a member class template named by
   nested-name-specifier template identifier (libc++'s
   __xref<_Tp>::template __apply). */
template <class T> struct xref {
    template <class U> struct apply {
        typedef U type;
    };
};
template <template <class> class A> struct holder {
    typedef typename A<long>::type type;
};
template <class T> using held_t = typename holder<xref<T>::template apply>::type;
using direct_t = holder<xref<int>::template apply>::type;
int main()
{
    held_t<char> a = 5;
    direct_t b = 6;
    if (sizeof(a) != sizeof(long) || sizeof(b) != sizeof(long))
        return 1;
    return static_cast<int>(a + b) - 11;
}
