/* diag-vxx-flags: -std=c++23 */
/* [impl.clang]: the notes that say why a constraint is not satisfied: the atomic constraint or requirement that decides, with its arguments */
namespace notes {
template <class T, class U> concept same = __is_same(T, U);
template <class T> concept big = sizeof(T) > 4;
template <class T> constexpr bool sg = false;
template <class T> concept inc = requires(T t) { ++t; };
template <class T> concept der = requires(T t) { *t; typename T::x; { t.f() } -> same<int>; requires big<T>; };
template <class T> concept eq = requires(T a, T b) { a == b; };
template <class T> concept all = big<T> && inc<T>;
template <class T> concept any = big<T> || sg<T>;
struct s {}; struct d {}; bool operator==(d, d) = delete;
struct p { int operator*(); }; struct q : p { using x = int; }; struct r : q { long f(); }; struct w : q { int f(); };
static_assert(big<s>); static_assert(inc<s>); static_assert(der<s>); static_assert(der<p>); static_assert(der<q>); static_assert(der<r>); static_assert(der<w>);
static_assert(eq<d>); static_assert(all<s>); static_assert(any<s>); static_assert(!big<long>); static_assert(sg<s>); static_assert(big<long> && inc<s>); static_assert(same<int, long>, "msg");
template <class T> requires all<T> void f(T); void g() { f(s()); }
}
namespace words {
template <class T> concept big = sizeof(T) > 4;
struct s { void f(); }; struct no { using v = int; };
template <class T> concept c1 = requires(T t) { { t.f() } noexcept; };
template <class T> concept c2 = requires(T t) { { t.f() } -> big; };
template <class T> concept c3 = T::value;
template <class T> concept c5 = requires(typename T::x t) { t; };
template <class T> concept c6 = requires(T t) { requires sizeof(T) > 7 && big<T>; };
template <class T> concept c7 = !big<T> && !big<int>  && sizeof(T) == 2;
template <class T> concept c8 = (big<T> && c1<T>) || (big<T>);
template <class T, class U> concept tw = sizeof(T) == sizeof(U) + 1;
template <class T> concept c10 = tw<T, int>;
template <class... T> concept pk = (big<T> && ...);
template <class T, int N> concept c11 = N == 3 && big<T>;
template <class T> concept c12 = requires(T t) { t.f(1, 2); t.g; };
template <class T> concept c13 = requires { requires requires(T t) { t.zz(); }; };
template <class T> concept c14 = (T::v::k && true);
template <class T> concept c15 = requires(T a, T b) { a + b; a[0]; };
template <class T> constexpr bool v = false; template <class T> concept c17 = v<T>;
static_assert(c1<s>);
static_assert(c2<s>);
static_assert(c3<s>);
static_assert(c5<s>);
static_assert(c6<s>);
static_assert(c7<s>);
static_assert(c8<s>);
static_assert(c10<s>);
static_assert(pk<long, s>);
static_assert(c11<s, 3>);
static_assert(c12<s>);
static_assert(c13<s>);
static_assert(c14<no>);
static_assert(c15<s>);
static_assert(c17<s>);
static_assert(big<s> || c17<s>);
static_assert(requires { requires big<s>; });
template <class T> requires (sizeof(T) > 8) struct X {}; X<int> x;
template <big T> struct Y {}; Y<char> y;
template <big T> void f(T); void g() { f('c'); }
big auto q = 'c';
}
namespace operators {
struct s {}; struct d { d operator++(int) = delete; d &operator--() = delete; int operator[](int) = delete; int operator[](int) const = delete; int operator()(int) = delete; int *operator->() = delete; };
void f(s a, d b, const d c) { ++a; --a; a++; a--; b++; --b; ++b; b[1]; c[1]; b(1); a[1]; a(1); b->x; }
template <class T> void g(T a) { ++a; --a; a++; a--; a[1]; } void h() { g(s()); }
}
namespace spelled {
template <class T, class U> constexpr bool is_same_v = false;
template <class T> constexpr bool is_same_v<T, T> = true;
template <class T, class U> concept same_as = is_same_v<T, U>;
template <class T> using reference = T &;
template <class T> concept it = requires(T t) { { *t } -> same_as<reference<T>>; };
template <class T> concept sg = is_same_v<reference<T>, int>;
template <class T> concept none = requires(T t) { t; };
struct a { int operator*(); };
static_assert(it<a>);
static_assert(sg<a>);
static_assert(none<void>);
}
