/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* explicit specializations, dependent type names, objects of incomplete parts */

namespace n1 {
template <class T> constexpr bool f() { static_assert(sizeof(T) == 4); return true; }
static_assert(f<int>());
} // namespace n1

namespace n2 {
template <class T> struct A { enum E : T::type {}; };
} // namespace n2

namespace n3 {
template <class T> void g() { auto l = [](T::type) {}; }
} // namespace n3

namespace n4 {
template <typename T> T ft(T t) { return t; }
template <> char ft(char c) { return c; }
template <> constexpr char ft(char nl);
struct S { template<typename T> constexpr T f(); template <typename T> T g() const; };
template <> int S::f() const { return 1; }
template <> constexpr int S::g() { return 0; }
template <> int S::g() const;
template <> char S::g() { return 0; }
template <> double S::g() const { return 0; }
} // namespace n4

namespace n5 {
template <class> concept C = true;
C<> f();
C g();
C<int> h();
} // namespace n5

namespace n6 {
template <typename T> struct foo {}; template <typename T> concept bar = foo<T>::baz;
static_assert(requires { requires bar<int>; });
static_assert(!requires { requires bar<int>; });
} // namespace n6

namespace n7 {
class incomplete; incomplete a3[3](1,2,3); incomplete a[3]; incomplete b[2] = {1, 2};
} // namespace n7

namespace n8 {
struct foo { int a; class incomplete b; }; foo a1(0); struct qux : foo {}; qux a4(0); struct fred { foo a[3]; }; fred a5(0);
} // namespace n8

namespace n9 {
struct A {}; void operator<(void (*fp)(), A); void f() {}
int main() { A a; f < a; }
} // namespace n9
