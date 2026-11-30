/* [over.match.best]/2.7, [temp.constr.order]: of two members of a class
   template's specialization with one signature whose trailing
   requires-clauses are both satisfied, the more constrained one is called
   (constructors and member functions alike); [temp.expl.spec]/1.3: an
   explicit specialization of the member names that one */
template <typename T> concept C = sizeof(T) > 2;
template <typename T> concept D = C<T> && sizeof(T) > 4;
template <typename T> struct S {
    int v;
    S() requires C<T> { v = 1; }
    S() requires D<T> { v = 2; }
    int f() requires C<T> { return 10; }
    int f() requires D<T> { return 20; }
    int g() const requires D<T>;
    int g() const requires C<T>;
};
template <typename T> int S<T>::g() const requires D<T> { return 200; }
template <typename T> int S<T>::g() const requires C<T> { return 100; }
template <int I> concept big = I >= 4;
template <int I> concept small = I < 8;
template <int I> struct A {
    static int f() { return 0; }
    static int f() requires big<I> && small<I> { return 1; }
    static int f() requires big<I> { return 2; }
};
template <> int A<4>::f() { return 4; }
int main()
{
    if (A<3>::f() != 0 || A<5>::f() != 1 || A<9>::f() != 2 || A<4>::f() != 4)
        return 4;
    S<char[8]> a;
    S<char[3]> b;
    if (a.v != 2 || b.v != 1)
        return 1;
    if (a.f() != 20 || b.f() != 10)
        return 2;
    if (a.g() != 200 || b.g() != 100)
        return 3;
    return 0;
}
