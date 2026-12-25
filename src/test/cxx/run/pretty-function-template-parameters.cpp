/* cxx-run-flags: -std=c++20 -w -fno-sema2 */
// [ext:pretty_function] parameters of the enclosing templates of a lambda.
static const char *const expected[] = {
    "auto C<Q>::g(Q, I, X, V<Q>, typename V<Q>::type, C<Q>, const Q *const *, void (*)(Q), Q C<Q>::*)::(lambda)::operator()() const [T = Q]",
    "void C<Q>::g(Q, I, X, V<Q>, typename V<Q>::type, C<Q>, const Q *const *, void (*)(Q), Q C<Q>::*)::L::m() [T = Q]",
    "auto h()::(lambda)::operator()() const",
    "auto h(int, char, Q)::(lambda)::operator()() const",
    "auto k(Q, I, V<Q>, typename V<Q>::type, ...)::(lambda)::operator()() const",
    "auto n(int &&, const int &, int (&)[2])::(lambda)::operator()() const",
};
static unsigned at, failed;
static void check(const char *name)
{
    if (at >= sizeof expected / sizeof *expected ||
        __builtin_strcmp(name, expected[at]))
        failed = 1;
    at++;
}
#define P check(__PRETTY_FUNCTION__)
using I=int; template<class T> struct V{ using type=T; };
struct Q{};
template<class T> struct C{ using X=T; void g(T a, I b, X c, V<T> d, typename V<T>::type e, C f, const T*const h[3], void(*i)(T), T C::*j){ [&]{P;}(); struct L{void m(){P;}}; L().m(); }  };
template<class...K> void h(K...k){ [&]{P;}(); }
template<class K> void k(K k, I b, V<K> d, typename V<K>::type e, ...){ [&]{P;}(); }
template<class K> void n(K&&, const K&, K(&)[2]){ [&]{P;}(); }
int main()
{
    C<Q> c; c.g({},1,{},{},{},c,0,0,0); h(); h(1,'c',Q{}); k(Q{},1,{},{}); int a[2]; n(1,2,a);
    return failed || at != sizeof expected / sizeof *expected;
}
