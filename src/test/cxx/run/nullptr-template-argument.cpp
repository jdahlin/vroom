/* [temp.arg.nontype]/2: an argument of type std::nullptr_t is any converted
   constant expression of the type, not only the literal nullptr */
using nt = decltype(nullptr);
template <bool B, class A, class C> struct cond { using type = A; };
template <class A, class C> struct cond<false, A, C> { using type = C; };
template <bool B, class A, class C> using cond_t = typename cond<B, A, C>::type;
template <class T, nt = nullptr> struct P { static constexpr int v = 1; };
template <class T> struct P2 { static constexpr int v = 2; };
template <class T, class X, X> struct I { static constexpr int v = 3; };
template <class T> struct Q {
    static constexpr int v = I<T, cond_t<false, T, nt>, (cond_t<false, T, nt>())>::v;
    static constexpr int w = P<T, (cond_t<false, T, nt>())>::v;
};
template <nt N> struct R { static constexpr int v = 4; };
int main() { return Q<int>::v + Q<int>::w + R<nt{}>::v - 8; }
