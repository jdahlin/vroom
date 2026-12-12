/* [temp.class.spec.match]/2, [temp.deduct.type]/13: a partial
   specialization's non-type parameter whose type (T, int) is not the
   primary's (typename T::value_type) is deduced from the argument, and
   the specialization it selects is the one used. */
struct X { typedef int value_type; };
template <typename T> struct Y { typedef T value_type; };
template <typename T, typename T::value_type N> struct A { enum { which = 0 }; };
template <int N> struct A<X, N> { enum { which = 1, value = N }; };
template <typename T, T N> struct A<Y<T>, N> { enum { which = 2, value = N }; };
template <int, typename T, typename T::value_type> struct B { enum { which = 0 }; };
template <int N> struct B<0, X, N> { enum { which = 1 }; };
template <typename T, T N> struct B<0, Y<T>, N> { enum { which = 2, value = N + 1 }; };
template <typename T, typename T::value_type N> struct C { enum { which = 0 }; };
template <typename T, long N> struct C<Y<T>, N> { enum { which = 3, value = N * 2 }; };
int main()
{
    if (A<X, 5>::which != 1 || A<X, 5>::value != 5)
        return 1;
    if (A<Y<int>, 7>::which != 2 || A<Y<int>, 7>::value != 7)
        return 2;
    if (B<0, X, 0>::which != 1 || B<0, Y<int>, 4>::which != 2 ||
        B<0, Y<int>, 4>::value != 5 || B<1, Y<int>, 4>::which != 0)
        return 3;
    if (C<Y<short>, 3>::which != 3 || C<Y<short>, 3>::value != 6)
        return 4;
    return 0;
}
