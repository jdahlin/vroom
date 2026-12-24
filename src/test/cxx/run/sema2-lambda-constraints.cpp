/* cxx-run-flags: -fsema2 -w */
extern "C" int printf(const char *, ...);
/* [temp.constr.constr]: a lambda-expression's constraints name the parameters
   of the concept or the variable template it is written in */
template <int N> concept Fits = requires { []<class T> requires(sizeof(T) >= N) (T) {}(1); };
static_assert(Fits<1> && !Fits<8>);
template <int N> concept Large = requires { [](auto x) requires(N > 2) {}(1); };
static_assert(!Large<1> && Large<8>);
template <class... T> concept Covers = requires { []<class... U> requires(sizeof...(U) >= sizeof...(T)) (U...) {}(1); };
static_assert(Covers<int> && !Covers<int, int>);
template <int N> int v = [](auto x) requires(sizeof(x) == N) { return N; }(1);
/* ... an init-capture, and a variable around it, in its own head */
template <int N> struct V {};
int sink(V<0>, V<1>) { return 1; }
auto outer = [](auto... z) {
    return [... w = z](auto x) requires requires { sink(w...); } { return x + sink(w...); };
};
template <int N> int connect()
{
    int x = N, y = N;
    return [x, y = y]() requires requires { x; } { return x + y; }() +
           [x](auto) requires (sizeof(x) == 4) { return x; }(1);
}
/* [abi:expressions]: ... as their symbols name them, and a
   requires-expression with nothing dependent in it */
int two(int, int) { return 1; }
template <class... T> int pack(T... z) { return [... y = z](auto) requires requires { two(y...); } { return 1; }(1); }
template <class... T> int around(T... z) { return [z...](auto) requires requires { two(z...); } { return 1; }(1); }
template <class T> int local(T) { int k = 2; return [k](auto) requires requires { two(k, 1); } { return 1; }(1); }
template <int N> int number() { return [y = N](auto) requires requires { y + 1; } { return 1; }(1); }
template <class T> int plain(T) requires requires(int a) { a + 1; two(1, 1); int(); } { return 1; }
/* [expr.prim.this]/2: a member template called in a trailing requires-clause */
struct Size {
    template <class T> int go(T t) { return t; }
    template <class T> int size(T t) requires requires { go(t); } { return go(t) + 1; }
    template <class T> int named(T t) requires requires { go<T>(t); } { return go(t) + 2; }
};
int main()
{
    printf("%d %d %d\n", v<4>, outer(V<0>{}, V<1>{})(1), connect<42>());
    printf("%d\n", pack(1, 2) + around(1, 2) + local(1) + number<1>() + plain(1));
    printf("%d %d\n", Size().size(1), Size().named(1));
}
