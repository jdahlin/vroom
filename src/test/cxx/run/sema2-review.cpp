/* cxx-run-flags: -fsema2 */
/* the accepted halves of PR #1516's review findings: requirements that
   are false, partial specialization matching, qualified concept-ids in
   mangled names, union initialization */
namespace A {
namespace B { template <class T> concept C = true; }
template <class T> requires B::C<T> int f(T) { return 0; }
template <class T> requires A::B::C<T> int g(T) { return 0; }
template <class T> requires ::A::B::C<T> int h(T) { return 0; }
}
template <class T> concept G = true;
template <class T> requires ::G<T> int k(T) { return 0; }
template <A::B::C T> int tc(T) { return 0; }

template <class T> concept X = requires { typename T::x; };
struct Private { private: using x = int; };
struct Public { using x = int; };
static_assert(!X<Private> && X<Public>);
template <class T> concept D = requires(T t) { 1; };
template <class T> concept U = requires(T) { 1; };
static_assert(!D<void> && !U<void> && D<int>);

template <class T> struct P { int i; };
template <class T> requires false struct P<T *> { char i; };
static_assert(sizeof(P<int *>) == 4);
template <class T, class V> struct Q {};
template <class T, class V> struct Q<T *, V *> { int i; };
template <class T, class V> struct Q<T *, V> {};
template <class T, class V> struct Q<T, V *> {};
static_assert(sizeof(Q<int *, int *>) == sizeof(int));
template <class T> struct R {};
template <class T> struct R<const T> { int i; };
template <class T> struct R<volatile T> { int i, j; };
static_assert(sizeof(R<const int>) == 4 && sizeof(R<volatile int>) == 8);
template <class T> int a[3];
static_assert(sizeof(a<int>) == 12);

union W { int a; int b = 2; };
template <class T> union V { T a; T b = 3; };

int main()
{
    W w{};
    V<int> v{};
    W x{1};
    return w.b + v.b + x.a - 6 + A::f(1) + A::g(1) + A::h(1) + k(1) + tc(1);
}
