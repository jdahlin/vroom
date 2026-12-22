/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr], [temp.dep.constexpr], [temp.names]: values named through a
   dependent qualifier */
struct Op {
    static constexpr int value = 5;
    enum { e = 2 };
    static int twice(int a) { return 2 * a; }
    static int over(int) { return 1; }
    static int over(char) { return 2; }
    template <int N> static int plus(int a) { return a + N; }
    template <class U> static constexpr int size = sizeof(U);
    int field;
    int get() const { return field; }
    struct Caller { int operator()(int a) const { return a + 100; } };
    static Caller object;
    int operator+(int a) const { return field + a; }
};
Op::Caller Op::object;

/* E1 */
template <class T> int values()
{
    int (*f)(int) = &T::twice;
    int (*g)(char) = &T::over;
    int T::*m = &T::field;
    int (T::*mf)() const = &T::get;
    T t{3};
    return T::value + T::e + f(1) + T::twice(2) + g('a') + t.*m + (t.*mf)() +
           (int)sizeof(T::field) + (int)sizeof(decltype(T::field));
}
/* E2, E3 */
template <class T> int calls()
{
    int (*f)(int) = &T::template plus<3>;
    return T::object(1) + T::template plus<2>(1) + f(1) + T::template size<char>;
}
/* E12 */
template <int N> struct Num { static constexpr int n = N; };
template <class T> struct Constant {
    static_assert(T::value > 0);
    int array[T::value];
    enum { big = T::value * 2 };
    int pick(int v)
    {
        switch (v) {
        case T::value:
            return 1;
        }
        return 0;
    }
    Num<T::value + 1> next;
    static constexpr bool nothrow = noexcept(T::twice(1));
};
/* E4: operator-function-id through a qualifier */
template <class T> int by_operator()
{
    T t{10};
    int (T::*p)(int) const = &T::operator+;
    return (t.*p)(1) + t.operator+(2) + t.T::operator+(3);
}

/* [abi:expressions]: unresolved names in signatures, through a decltype
   qualifier too */
struct Spelled {
    static const int k = 1;
    struct Q {
        static const int k = 2;
    };
};
template <class T> int spelled(T t, decltype(decltype(t)::k) x) { return x; }
template <class T> int spelled_nested(T t, decltype(decltype(t)::Q::k) x)
{
    return x;
}

int main()
{
    if (spelled(Spelled(), 3) + spelled_nested(Spelled(), 4) != 7)
        return 100;
    if (values<Op>() != 5 + 2 + 2 + 4 + 2 + 3 + 3 + 4 + 4)
        return 1;
    if (calls<Op>() != 101 + 3 + 4 + 1)
        return 2;
    Constant<Op> c;
    if (sizeof(c.array) != 5 * sizeof(int) || Constant<Op>::big != 10 ||
        c.pick(5) != 1 || decltype(c.next)::n != 6 || Constant<Op>::nothrow)
        return 3;
    if (by_operator<Op>() != 11 + 12 + 13)
        return 4;
    return 0;
}
