/* [temp.class.spec.match]/2: a partial specialization's argument that is
   a defaulted parameter whose default is value-dependent (an unnamed
   enumeration's enumerator of the previous arguments) is non-deduced; the
   deduced arguments are substituted and compared (LLVM's
   packed_endian_specific_integral<V, E, A, PickAlignment<V, A>::value>
   and its ScalarTraits) */
typedef decltype(sizeof 0) size_t;
template <class T, int A> struct Pick {
    enum { value = A + sizeof(T) - sizeof(T) };
};
template <typename V, size_t A, size_t ALIGN = Pick<V, A>::value>
struct Packed { };
template <typename T> struct Traits {
    static const int value = 0;
};
template <typename V, size_t A> struct Traits<Packed<V, A> > {
    static const int value = 7;
};
int main()
{
    if (Traits<Packed<int, 1> >::value != 7)
        return 1;
    if (Traits<Packed<int, 1, 1> >::value != 7)
        return 2;
    if (Traits<int>::value != 0)
        return 3;
    return 0;
}
