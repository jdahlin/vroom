/* cxx-run-flags: -fsema2 -w */
extern "C" int printf(const char *, ...);
/* [temp.arg.nontype]: arguments of complex and vector types */
template <auto V> int f() { return 0; }
int a = f<1 + 0i>() + f<0 + 0i>() + f<0 + 2i>() + f<1.0f + 0.0fi>() + f<0.0f + 1.0fi>();
struct S { _Complex int c; int d; };
int b = f<S{1 + 2i, 3}>() + f<S{0i, 3}>() + f<S{1 + 2i}>();
template <_Complex int V> struct T {};
template <_Complex int V> int t(T<V>) { return __real__ V * 10 + __imag__ V; }
template <_Complex int> struct CI {};
using A = CI<1 + 3i>;
using A = CI<3i + 1>;
template <class U, U V> struct G { static constexpr U value = V; };
static_assert(__imag__ G<_Complex int, 1 + 3i>::value == 3);
typedef int int4 __attribute__((vector_size(16)));
template <int4 V> int lanes() { return V[0] * 1000 + V[1] * 100 + V[2] * 10 + V[3]; }
/* [temp.param]/8: naming a template parameter object does not copy it */
struct Counts { int n; constexpr Counts(int n = 0) : n(n) {} constexpr Counts(const Counts &a) : n(a.n + 1) {} };
template <Counts a> struct X {};
template <Counts a> constexpr int copied(X<a>) { return a.n; }
static_assert(copied(X<Counts{}>()) == 0);
/* [temp.class.order] of parameters whose class is deduced */
template <int> struct B {};
template <class T, class U, B a> struct P;
template <class T, B a> struct P<T, int, a> { static constexpr int n = 1; };
template <class T, B a> struct P<T *, int, a> { static constexpr int n = 2; };
template <class T, B a> struct P<T, T, a> { static constexpr int n = 3; };
template <class T, B<0> a> struct P<T, T, a> { static constexpr int n = 4; };
B<0> zero;
B<1> one;
static_assert(P<void, int, zero>::n == 1 && P<int *, int, zero>::n == 2);
static_assert(P<float, float, zero>::n == 4 && P<float, float, one>::n == 3);
/* [impl.clang]: beside a function that takes the arguments as they are no
   template is deduced */
template <typename T> struct Oops { static_assert(sizeof(T) == 0); static constexpr bool value = true; };
template <class O> concept Operator = Oops<O>::value;
template <Operator O> int beside(O) { return 1; }
int beside(int) { return 2; }
/* CWG2327: the constructor before the conversion function */
struct Any { template <typename V> Any(V &&) {} };
struct Converts { operator Any() = delete; };
static_assert(__is_constructible(Any, Converts));
/* CWG1391: a parameter that depends on nothing takes a constructor's ellipsis */
struct Ellipsis { Ellipsis(...) {} };
template <class T> int late(Ellipsis, T t) { return t; }
int main()
{
    printf("%d %d %d\n", a + b, t(T<1 + 2i>()), lanes<int4{1, 2, 3, 4}>());
    int n = 0;
    printf("%d %d\n", beside(n), late(42, 24));
}
