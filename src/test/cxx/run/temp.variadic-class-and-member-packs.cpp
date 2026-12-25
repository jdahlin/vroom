/* [temp.variadic]/5: an expansion of a class template's pack and its member template's, in a parameter, in a
   member alias template, and in a deduction guide's */
template <class A, class B> struct P { A a; B b; };
template <class...> struct L {};
template <class A, class B> inline constexpr bool same = false;
template <class A> inline constexpr bool same<A, A> = true;
struct M { int a[4]; int b[5]; };

template <typename... T> struct Z {
    template <typename... U> int f(P<T, U>... p) { return int(sizeof...(U)) * 10 + (0 + ... + int(p.b)); }
    template <typename... U> int g(int, P<T, U> *... p) { return int(sizeof...(U)) + 5 + (0 + ... + int(p->a)); }
    template <int... U> int h(int (T::*...)[U]) { return (0 + ... + U); }
};
template <typename... T> struct Zipped {
    template <typename... U> using Zip = L<P<T, U>...>;
    template <typename U1, typename U2> static Zip<U1, U2> z(U1, U2) { return {}; }
    using R = Zip<char, short>;
};
static_assert(same<Zipped<int, long>::R, L<P<int, char>, P<long, short>>>);
static_assert(same<decltype(Zipped<int, long>::z(1, 'c')), L<P<int, int>, P<long, char>>>);

/* [over.match.class.deduct]/1: guides of such constructors */
template <typename... T> struct D {
    template <typename... U> using B = int(int (*...p)(T, U));
    int n;
    template <typename U1, typename U2> D(B<U1, U2> *f, U1, U2, T...) : n(f(nullptr, nullptr)) {}
};
int called(int(int, char), int(long, short)) { return 7; }
template <auto...> struct X {};
template <typename T, typename... Ts> struct A {
    int n = sizeof...(Ts);
    template <Ts... Ns, T *...Ps> A(X<Ps...>, Ts (*...)[Ns]) { n = n * 100 + (0 + ... + int(Ns)); }
};
int arr1[3], arr2[3];
short arr3[4];
template <template <typename V, V> typename> struct Y {};
template <typename T, T V> struct BB {};
template <typename T> struct C {
    int n;
    template <template <typename V, V> typename W, typename U, U V = 3> C(T, Y<W>, U) : n(V) {}
};

/* [temp.expl.spec]/3, [temp.deduct.decl]/2: an explicit specialization in a class template is of the template
   whose constraints the class's arguments satisfy */
template <typename T> struct S {
    template <typename U> static constexpr int f(U) { return 5; }
    template <typename U> static constexpr int f(U) requires(sizeof(T) == 1) { return 6; }
    template <> constexpr int f(int) { return 1; }
};
static_assert(S<char>::f(0) == 1 && S<char>::f(0L) == 6);
static_assert(S<char[2]>::f(0) == 1 && S<char[2]>::f(0L) == 5);

int main()
{
    P<int, char> q{1, 2};
    if (Z<int, long>().f(P<int, char>{1, 2}, P<long, short>{3, 4}) != 26 || Z<int>().g(1, &q) != 7)
        return 1;
    if (Z<M, M>().h(&M::a, &M::b) != 9)
        return 2;
    D d(called, 'c', short(1), 1, 2L);
    static_assert(same<decltype(d), D<int, long>>);
    if (d.n != 7)
        return 3;
    A a(X<&arr1, &arr2>{}, &arr1, &arr2, &arr3);
    static_assert(same<decltype(a), A<int[3], int, int, short>>);
    if (a.n != 310)
        return 4;
    C c(1, Y<BB>{}, 2);
    static_assert(same<decltype(c), C<int>>);
    if (c.n != 3)
        return 5;
    return 0;
}
