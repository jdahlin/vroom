/* cxx-run-flags: -std=c++20 -fsema2 */
// (-fsema2, also where the previous analysis is the default: that one refuses a
// subscript here, or takes the dangling references for constants)
// [class.temporary]/6: what does not extend a temporary, beside what does: a
// function's result (std::move, std::forward), a pointer's
// element (the unary plus, *), the omitted operand of ?:, evaluated once.
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };
template <class T> constexpr typename remove_reference<T>::type &&move(T &&t) noexcept
{ return static_cast<typename remove_reference<T>::type &&>(t); }
template <class T> constexpr T &&forward(typename remove_reference<T>::type &t) noexcept
{ return static_cast<T &&>(t); }
template <class T> constexpr T &&forward(typename remove_reference<T>::type &&t) noexcept
{ return static_cast<T &&>(t); }
}
extern "C" int printf(const char *, ...);
struct D { int v; D(int n) : v(n) {} ~D() { printf("~%d ", v); } };
struct W { D d; D ar[2]; W(int n) : d(n), ar{n + 1, n + 2} {} };
struct G { int v[2]; int n; G(int n) : v{n, n + 1}, n(n) {} ~G() { printf("~G%d ", n); } };
int made;
struct N { int n[2]; int one; N() : n{0, 2}, one(0) { made++; } };

/* a dangling reference read is no constant */
struct A { int a[2] = {1, 2}; };
template <int> struct I {};
template <class T> constexpr int plus() { const int &r = (+T().a)[1]; return r; }
template <class T> constexpr int moved() { const int &r = std::move(T().a[1]); return r; }
template <class T> constexpr int whole() { const int &r = T().a[1]; return r; }
template <class T> concept Plus = requires { typename I<plus<T>()>; };
template <class T> concept Moved = requires { typename I<moved<T>()>; };
template <class T> concept Whole = requires { typename I<whole<T>()>; };
static_assert(!Plus<A> && !Moved<A> && Whole<A>);

int main() {
  int N::*one = &N::one;
  { const int &r = N().n[1] ?: N().n[0]; printf("made %d\n", made); made = 0; }
  { const int &r = N().*one ?: N().n[1]; printf("made %d\n", made); made = 0; }
  { const int &r = N().one ?: N().n[1]; printf("made %d\n", made); }
  { const int &q = (+G(10).v)[0]; printf("plus\n"); }
  { const int &q = *G(12).v; printf("indirection\n"); }
  { const int &q = std::move(G(13).v[0]); printf("move of element\n"); }
  { const int &q = std::move(G(14).v)[0]; printf("element of move\n"); }
  { const D &q = std::forward<W>(W(20)).ar[1]; printf("forward\n"); }
  { const G &q = std::move(G(15)); printf("move\n"); }
  { const int &q = std::move(G(16).n); printf("move of member\n"); }
  { const int &q = (G(11).v)[0]; printf("parentheses %d ", q); } printf("\n");
  { const G &q = static_cast<G &&>(G(18)); printf("cast %d ", q.n); } printf("\n");
  { const int &q = static_cast<G &&>(G(19)).v[1]; printf("element of cast %d ", q); } printf("\n");
}
