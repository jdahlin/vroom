/* [temp.inst]/4: the definition of a static data member of a class
   template's specialization is instantiated where the completeness of its
   type matters: an array of unknown bound in the class gets its bound from
   the out-of-class definition ([basic.types]/6); an explicit
   specialization ([temp.expl.spec]) gives its own */
template <class T> struct A {
    static int i[];
};
template <class T> int A<T>::i[4];
template <> int A<int>::i[] = {1, 2};

template <class T> struct B {
    static T v[];
};
template <class T> T B<T>::v[] = {T(1), T(2), T(3)};

int n = sizeof(A<char>::i);
int m = sizeof(A<int>::i);

int main()
{
    if (n != 16 || m != 8)
        return 1;
    if (sizeof(B<short>::v) != 6 || sizeof(B<long>::v) != 3 * sizeof(long))
        return 2;
    A<char>::i[3] = 7;
    int *p = A<char>::i;
    if (p[3] != 7 || A<int>::i[1] != 2 || B<short>::v[2] != 3)
        return 3;
    return 0;
}
