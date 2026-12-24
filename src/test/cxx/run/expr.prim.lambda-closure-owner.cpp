/* cxx-run-flags: -std=c++20 -fsema2 */
//% flags -std=c++20
/* [expr.prim.lambda.closure]/1, [abi:closure-types]: a closure type is of the
   variable, member or class specialization it is written in, whichever
   function asks for the instantiation: the units share the variable
   (weak, not a copy each).  Its type is one type however often a
   typedef-name of it is named, and an alias template may be named with
   another template's parameter. */
template <class T> auto counter = [n = T(0)]() mutable { return ++n; };

template <int V> struct Holds {
    static inline auto next = [n = V]() mutable { return ++n; };
    static constexpr auto value = [] { return V; };
    static int late;
    decltype([] { return V + 1; }) member;
    using Alias = decltype([] { return V + 2; });
    Alias one, other = one;
    int through()
    {
        Alias copied = one;
        other = copied;
        return other();
    }
};
template <int V> int Holds<V>::late = [] { return V * 2; }();

struct Plain {
    static constexpr auto value = [] { return 5; };
};

template <class U> using Made = decltype([] { return U(7); });
template <class T> struct Members {
    Made<T> made;
};
template <class T> int named_twice()
{
    using Same = decltype([] { return T(9); });
    Same a;
    Same b = a;
    a = b;
    return a() + Made<T>()();
}
template <class... T> int right(T... t)
{
    return ([t] { return t; }() - ... - 0);
}

int main()
{
    counter<int>();
    if (counter<int>() != 2)
        return 1;
    Holds<3>::next();
    if (Holds<3>::next() != 5 || Holds<3>::value() != 3 || Holds<3>::late != 6)
        return 2;
    Holds<3> h;
    if (h.member() != 4 || h.through() != 5)
        return 3;
    if (Plain::value() != 5 || Members<int>().made() != 7)
        return 4;
    if (named_twice<int>() != 16 || right(9, 4, 2) != 7)
        return 5;
    return 0;
}
