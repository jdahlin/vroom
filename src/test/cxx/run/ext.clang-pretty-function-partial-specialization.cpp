/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:clang_predefined_names]: a partial specialization's own name is printed with the arguments it writes
extern "C" int puts(const char *);
template <class, class> struct F;
template <class Q, class R> struct F<R *, Q> {
    void z(F) { puts(__PRETTY_FUNCTION__); }
    struct N { void y(const F &, N *) { puts(__PRETTY_FUNCTION__); } };
};
template <class T, int N> struct G;
template <class T> struct G<const T, 3> { void z(G &) { puts(__PRETTY_FUNCTION__); } };
template <class T> struct G<F<T *, G<T, 1>>, 3> { void z(G &) { puts(__PRETTY_FUNCTION__); } };
#define P { puts(__PRETTY_FUNCTION__); }
template<bool,class T=void>struct En{using type=T;}; template<int N,class=void>struct S;
template<int N>struct S<N,typename En<N < 4>::type>{ void f(S) P };
template<bool> struct Bo{}; template<class T, class=void> struct Q; template<class T> struct Q<Bo<sizeof(T)<4>, T> { void f(Q) P }; 
template<int N> struct S<N, Bo<(N > 3)>> { void f(S) P }; template<int N> struct S<N, Bo<(N >> 1) == 2 && !(N + 1)>> { void f(S) P };
template<class T> struct Q<T(int), char> { void f(Q) P }; template<class T> struct Q<T(*)(int, char), char> { void f(Q) P };
template<class T> struct Q<T(&)[3], const T*> { void f(Q) P }; template<class T, class C> struct Q<T C::*, long> { void f(Q) P };
template<class T> struct Outer { template<class U, class W> struct I; template<class U> struct I<U, T> { void f(I) P }; template<class U> struct I<U*, U> { void f(I) P }; template<class A> struct J { void f(J) P }; };
void written()
{
     S<1>().f({}); S<9, Bo<true>>().f({}); Q<char(int),char>().f({}); Q<char(*)(int,char),char>().f({}); Q<int(&)[3], const int*>().f({}); Q<int S<1>::*, long>().f({}); Outer<int>::I<char,int>().f({}); Outer<int>::I<char*,char>().f({}); Outer<int>::J<char>().f({}); }

int main()
{
    written();
    F<int *, char> f;
    f.z(f);
    F<int *, char>::N n;
    n.y(f, &n);
    G<const int, 3> h;
    h.z(h);
    G<F<int *, G<int, 1>>, 3> g;
    g.z(g);
}
