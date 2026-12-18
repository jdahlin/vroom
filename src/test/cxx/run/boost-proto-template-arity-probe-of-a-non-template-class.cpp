// template_arity (boost/proto/detail/template_arity.hpp): sizeof of a call whose
// pointer-to-pointer argument deduces against no overload but the ellipsis.
template <int N> struct sized { typedef char type[N]; };
template <int N> struct num {};
sized<1>::type &helper(...);
template <template <class> class F, class T0>
sized<2>::type &helper(F<T0> **, num<1> *);
template <template <class, class> class F, class T0, class T1>
sized<3>::type &helper(F<T0, T1> **, num<2> *);

template <class T> struct one {};
template <class T, class U> struct two {};
struct plain {};

int main()
{
    int a = sizeof(helper((plain **)0, (num<1> *)0));
    int b = sizeof(helper((one<int> **)0, (num<1> *)0));
    int c = sizeof(helper((two<int, int> **)0, (num<2> *)0));
    int d = sizeof(helper((one<int> **)0, (num<2> *)0));
    return a == 1 && b == 2 && c == 3 && d == 1 ? 0 : 1;
}
