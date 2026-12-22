/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:mangling-compression]: a dependent <template-prefix> and a dependent
   template template-argument as substitution candidates, clang's symbols */
struct S {
    template <class U> struct X {
        using a = int;
        using b = long;
        template <class V> struct Y {
            using c = int;
        };
        static constexpr int n = 1;
    };
};
template <template <class> class Q> struct TT {
    using t = int;
};
template <int N> struct I {};
template <class T> int f1(typename T::template X<int>::a, typename T::template X<char>::b) { return 1; }
template <class T> int f2(typename T::template X<int>*, typename T::template X<int>*, typename T::template X<char>*) { return 1; }
template <class T> int f3(typename T::template X<T>::template Y<int>::c, typename T::template X<T>::template Y<char>::c, typename T::template X<T>::a) { return 1; }
template <class T> int f4(TT<T::template X>*, typename TT<T::template X>::t) { return 1; }
template <class T> int f7(TT<T::template X>, decltype(sizeof(TT<T::template X>))) { return 1; }
template <class T> int f8(T, decltype(decltype(T())::template X<int>::n) , typename T::template X<char>::a) { return 1; }
template <class T> int f9(T, I<T::template X<int>::n + T::template X<char>::n>*) { return 1; }
template <class T> int g1(TT<T::template X> *, TT<T::template X> &, typename T::template X<int>::a) { return 1; }
template <class T> int g2(TT<T::template X>, T*, TT<T::template X>*, typename T::template X<T>::a, typename T::template X<T>::b) { return 1; }
int main()
{
    TT<S::X> x;
    if (f1<S>(1, 2) + f2<S>(nullptr, nullptr, nullptr) + f3<S>(1, 2, 3) +
            f4<S>(nullptr, 1) + f7<S>({}, 1) + f8(S(), 1, 2) + f9(S(), nullptr) !=
        7)
        return 1;
    if (g1<S>(nullptr, x, 1) + g2<S>({}, nullptr, nullptr, 1, 2) != 2)
        return 2;
    return 0;
}
