/* [temp.over.link]/5, [abi:mangle.template-arg] literals for a parameter of dependent type: told apart by their value, mangled as an <expr-primary> */
/* cxx-run-flags: -std=c++20 */
template <class T, T V> using R = decltype(V + T{});
template <class T> R<T, 0> f(T);
template <class T> R<T, 0> f(T) { return 1; }
template <class T, T V> struct E {};
template <class T> int g(E<T, 0>);
template <class T> int g(E<T, 0>) { return 2; }
template <class T> int g(E<T, 1>) { return 3; }
template <class T> int h(E<T, true> *, E<T, 0> *) { return 4; }
template <class T, T V> using P = E<T, V>;
template <class T> int k(P<T, 1> *) { return 5; }
int main()
{
    return !(f(1) == 1 && g(E<int, 0>()) == 2 && g(E<int, 1>()) == 3 &&
             h<bool>(nullptr, nullptr) == 4 && k<long>(nullptr) == 5);
}
