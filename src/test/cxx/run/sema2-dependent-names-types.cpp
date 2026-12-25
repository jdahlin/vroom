/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/4-/6, [temp.dep.type], [dcl.type.elab], [basic.lookup.qual]: the
   forms a type is named by through a dependent qualifier */
struct Q {
    template <class U> struct X {
        struct Deep {
            template <int N> struct Y { static constexpr int v = N + sizeof(U); };
        };
        using type = U;
    };
    struct S { int m; };
    enum E { e0, e1, e2 };
    using Id = int;
    static constexpr int count = 3;
};
struct R { using type = long; static Q::S object; };

/* T1, Q1 */
template <class T> typename T::template X<char>::type scoped() { return 'a'; }
template <class T> int chain() { return T::template X<int>::Deep::template Y<2>::v; }
/* T2: implied typename where the context names a type */
template <class T> struct Implied {
    using Alias = T::Id;                      /* defining-type-id */
    T::Id member;                             /* member-declaration */
    T::Id method(T::Id a) { return a + 1; }   /* parameter, decl-specifier */
    auto trailing() -> T::Id { return 4; }    /* trailing return */
};
template <class T, class U = T::Id> U defaulted() { return 5; }
template <class T> T::Id at_namespace() { return 6; }
template <class T> int casts(long v) { return static_cast<T::Id>(v) + (int)sizeof(new T::Id(1)) * 0; }
/* T4 elaborated */
template <class T> int elaborated()
{
    struct T::S s{7};
    enum T::E e = T::e2;
    return s.m + e;
}
/* T5 */
template <class T> int functional() { return typename T::Id(3) + typename T::S{4}.m; }
/* Q2, Q4 */
template <class T> struct Decl {
    static decltype(T::object) make() { return {9}; }
};
template <class T> int by_decltype(T t)
{
    typename decltype(t)::template X<short>::type x = 2;
    return x + decltype(t)::count;
}
/* T3: typename of a non-dependent name in a template */
template <class T> struct NonDependent {
    typename Q::Id a = 1;
    typename Q::template X<int>::type b = 2;
    int sum() { return a + b; }
};
/* T6, T7: the current instantiation and unknown specializations */
template <class T> struct Base { using value_type = T; static constexpr int inherited = 8; };
template <class T> struct Current : Base<T> {
    using Self = Current;
    struct Nested { int n = 2; };
    typename Current<T>::Nested a;
    typename Current::Nested b;
    typename Self::Nested c;
    typename Current::value_type d = 3;
    int sum() { return a.n + b.n + c.n + d + Current<T>::inherited; }
};
template <class T> struct Current<T *> {
    using Type = T;
    typename Current<T *>::Type value = 4;
};

/* [temp.res]/5: the parameters of a declarator with a qualified
   declarator-id assume typename */
struct Sized {
    typedef int I;
};
template <class T> struct Outside {
    static int plus(typename T::I a, int b);
};
template <class T> int Outside<T>::plus(T::I a, int b) { return a + b; }

int main()
{
    if (Outside<Sized>::plus(2, 3) != 5)
        return 100;
    if (scoped<Q>() != 'a')
        return 1;
    if (chain<Q>() != 6)
        return 2;
    Implied<Q> i{1};
    if (i.method(i.member) != 2 || i.trailing() != 4 || Implied<Q>::Alias(1) != 1)
        return 3;
    if (defaulted<Q>() != 5 || at_namespace<Q>() != 6 || casts<Q>(11) != 11)
        return 4;
    if (elaborated<Q>() != 9)
        return 5;
    if (functional<Q>() != 7)
        return 6;
    if (by_decltype(Q{}) != 5)
        return 7;
    if (NonDependent<int>().sum() != 3)
        return 8;
    if (Current<long>().sum() != 17)
        return 9;
    if (Current<int *>().value != 4)
        return 10;
    return 0;
}
