/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* redeclarations, defaulted definitions, structured bindings, attributes
   and in-class initializers: clang's verdict of each */
namespace n1
{
extern int a;
namespace { extern int b; static int b; extern void f(); static void f(); }
void g() { extern int zz; }
} // namespace n1
namespace n2
{
void swallow(...);
template <typename T> void f();
  template <typename ...T> void g() {
    swallow([=] { void h(T); });
    swallow([=] { struct A : T {}; });
    swallow([=] { struct A : T... { using T::x; }; });
    swallow([=] { struct A : T... { using typename T::U; }; });
    swallow([=] { int arr[] = {T().x}; });
    swallow([=] { struct B : T... { B() : T{0} {} }; });
    swallow([=] { f<T>(); });
    swallow([=] { alignas(T) int y; });
    swallow([=] { [](T ...t) {
          [t]{}();
        } (T()...); });
    swallow([=] { T x; });
    swallow([=] { return T(); });
  }
} // namespace n2
namespace n3
{
void five_args(int, int, int, int, int);
template<int ...Values>
void e() {
  five_args(Values...); }
template void e<1, 2, 3, 4, 5, 6>();
} // namespace n3
namespace n4
{
void k() {
struct S *a = (1 == 1) ? new struct S : new struct S;
(void)new struct C{};
(void)new struct D; }
} // namespace n4
namespace n5
{
template <int P> struct X { static const int n = P; };
template <const int *P> struct X2 { static const int n = *P; };
template <class T> struct Y { static const int n = 0; int f() { return X2<&n>::n; } };
} // namespace n5
namespace n6
{
struct A0{};
void f() {
 auto [v1] = A0{}; }
} // namespace n6
namespace n7
{
int a1[1];
void f() {
 auto [v3, v4] = a1; }
} // namespace n7
namespace n8
{
void f() {
  __attribute__((ext_vector_type(3))) float v;
  auto [x,y,z]=v;
  auto *p=&x;
  auto [x1,y1]=v;
  auto &[x2,y2,z2]=v;
  x2 = y; }
} // namespace n8
namespace n9
{
float f() {
  _Complex float c;
  auto [re,im]=c;
  auto &[r2,i2]=c;
  r2 = 1;
  auto [q] = c;
  return re + i2; }
} // namespace n9
namespace n10
{
void f() {
  auto cl=[]{};
  auto [q]=cl; }
} // namespace n10
namespace n11
{
auto foo() { return foobar_; }
} // namespace n11
namespace n12
{
short short ss;
short int short s2;
} // namespace n12
namespace n13
{
struct ABC { ABCD ptr; };
static_assert(!__is_bitwise_cloneable(ABC));
static_assert(!__is_trivially_copyable(ABC));
} // namespace n13
namespace n14
{
struct S2 { static constexpr int b = 1; static const int c = 1; inline static const int d = 1; static int e; };
constinit const int S2::b;
constinit const int S2::c;
constinit inline const int S2::d;
constinit int S2::e;
} // namespace n14
namespace n15
{
struct A2 { A2(...); A2(const A2 &, ...); A2 &operator=(const A2&) const; };
A2::A2(...) = default;
A2::A2(const A2 &, ...) = default;
A2 &A2::operator=(const A2&) const = default;
} // namespace n15
namespace n16
{
template<class T> void g2() {
  void h() requires true;
  void h2() requires (sizeof(T) > 1); }
} // namespace n16
namespace n17
{
struct NU {
 [[no_unique_address]] void f();
 [[no_unique_address]] static int sa;
 [[no_unique_address]] static void sf();
 [[no_unique_address]] int b : 3;
 [[no_unique_address]] typedef int t;
};
[[no_unique_address]] int gg;
void hh([[no_unique_address]] int p) {
 [[no_unique_address]] int l; }
} // namespace n17
namespace n18
{
enum class Bob { a };
namespace Te { extern "C" void a(); using enum Bob; }
namespace Ten { void Foo() { extern void a(); }
using enum Bob;
auto v = a; }
} // namespace n18
namespace n19
{
class Dave { enum class E { x }; };
using enum Dave::E;
} // namespace n19
namespace n20
{
template <class T> enum class AA { x };
template <class T> struct A {};
using enum A<int>;
} // namespace n20
namespace n21
{
template <typename B> struct D : B {
  using enum Bob;
  using B::a;
};
} // namespace n21
namespace n22
{
template<class T> struct A { static T x = 5; };
template<class T> struct B { static volatile T x = 5; };
template<class T> struct C { static const T x = 5; };
template struct A<const int>;
} // namespace n22
namespace n23
{
template<class T> struct A { static T x = 5; };
template struct A<int>;
} // namespace n23
namespace n24
{
template<class T> struct A { static const T x = 5; };
template struct A<float>;
} // namespace n24
namespace n25
{
template<class T> struct A { static const T *x = 0; };
} // namespace n25
namespace n26
{
template<class T> struct A { static const T x = 5; };
template struct A<volatile int>;
} // namespace n26
namespace n27
{
template<class T> struct A { static const T x = 5; };
template struct A<int>;
} // namespace n27
namespace n28
{
struct F { static void m(); friend void F::m(); struct G { friend void F::m(); }; };
} // namespace n28
namespace n29
{
struct F { friend void F::m(); static void m(); };
} // namespace n29
