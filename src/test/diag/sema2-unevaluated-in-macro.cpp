/* diag-vxx-flags: -std=c++20 */
/* [impl.clang]: -Wunevaluated-expression says nothing in a macro's expansion */
#define THROWS(...) static_assert(!noexcept(__VA_ARGS__), "")
void take(int);
struct Copied { int i; };
void f(int i, Copied a, Copied b) {
  THROWS(take(--i));
  static_assert(!noexcept(take(--i)));
  bool assigned = noexcept(a = b);
}
