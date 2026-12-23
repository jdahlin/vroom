/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.const]/5: const, volatile and past-the-end objects in constant
   evaluation */
namespace n1
{
constexpr int h(int n) {
  static const int m = n;
  return m; }
} // namespace n1
namespace n2
{
constexpr int i(int n) {
  thread_local const int m = n;
  return m; }
} // namespace n2
namespace n3
{
constexpr int htonl(int x) {
  unsigned char arr[4] = { 1, 2, 3, 4 };
  return *reinterpret_cast<int*>(arr); }
} // namespace n3
namespace n4
{
constexpr int h2() {
    ({ if (true) {} });
    return 0; }
} // namespace n4
namespace n5
{
union E2 {} e2;
template<typename E>
  constexpr int f(E &a, int kind) {
    switch (kind) {
    case 0: { E e(a); return 0; }
    case 1: { E e(static_cast<E&&>(a)); return 0; }
    case 2: { E e; e = a; return 0; }
    case 3: { E e; e = static_cast<E&&>(a); return 0; }
    } }
constexpr int test2 = f(e2, 0);
constexpr int test5 = f(e2, 1);
constexpr int test8 = f(e2, 2);
constexpr int testb = f(e2, 3);
} // namespace n5
namespace n6
{
template <int N> constexpr int sum(const char (&Arr)[N]) {
  int S = 0;
  for (unsigned I = 0; I != N; ++I)
    S += Arr[I];
  return S; }
const char Cs[] = {'a', 'b'};
void foo() __attribute__((enable_if(sum(Cs) == 'a' + 'b', "")));
void run() { foo(); }
} // namespace n6
namespace n7
{
constexpr void PR28739(int n) {
  int *p = &n;
  p += (__int128)(unsigned long)-1; }
} // namespace n7
namespace n8
{
struct A { int n; constexpr A() : n(1) { n = 2; } };
struct B { const A a;
    constexpr B(bool mutate) { if (mutate) const_cast<A &>(a).n = 3; } };
constexpr B b(false);
static_assert(b.a.n == 2, "");
constexpr B bad(true);
} // namespace n8
namespace n9
{
struct C { int n; constexpr C() : n(1) { n = 2; } };
constexpr int f(bool get) {
    volatile C c;
    return get ? const_cast<int&>(c.n) : 0; }
static_assert(f(false) == 0, "");
static_assert(f(true) == 2, "");
} // namespace n9
namespace n10
{
int arr[3];
constexpr bool f() {
  int &r  = arr[3];
  return true; }
static_assert(f(), "");
} // namespace n10
