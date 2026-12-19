// [basic.scope.hiding]/2, [dcl.enum]/3: an enumeration name hidden by an
// enumerator a using-enum-declaration introduced is still the enumeration of
// the name: an enum-specifier of it declares the enumeration again.
enum class E { X };
enum X : int;
using enum E;
enum X : int { a = 5 };

namespace N {
enum class F { Y };
enum Y : long;
using enum F;
enum Y : long { b = 7 };
}  // namespace N

int main() {
  enum X x = a;
  if (static_cast<int>(x) != 5) return 1;
  if (static_cast<int>(X) != 0) return 2;
  enum N::Y y = N::b;
  if (static_cast<long>(y) != 7) return 3;
  return 0;
}
