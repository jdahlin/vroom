// [basic.scope.hiding]/2: an enumeration name and the name of a function
// template declared in the same region (in any order) share it: the function
// template hides the enumeration name, which an elaborated-type-specifier
// still finds.
template <class T> int E(T v) { return static_cast<int>(v) + 1; }
enum E { a = 2 };

enum F : int { b = 5 };
template <class T> int F(T v) { return static_cast<int>(v) + 2; }

namespace N {
void G();
template <class T> int G(T v) { return static_cast<int>(v) + 3; }
enum class G { c = 7 };
}

int main() {
  enum E e = a;
  if (E(1) != 2) return 1;
  if (e != 2) return 2;
  enum F f = b;
  if (F(1) != 3) return 3;
  if (f != 5) return 4;
  enum N::G g = N::G::c;
  if (N::G(1) != 4) return 5;
  if (g != N::G::c) return 6;
  return 0;
}
