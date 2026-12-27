// [enum.udecl]/2, [basic.scope.hiding]/2: a using-enum-declaration introduces
// the enumerators as a using-declaration for each does, so one hides the class
// of its name in the scope (an elaborated-type-specifier still finds the
// class), at namespace scope, in a block and in a class.
enum class E { a, b };
struct a { int n; };
using enum E;

struct S {
  struct b { int n; };
  using enum E;
  int get() const { return static_cast<int>(b); }
};

int block() {
  struct a { int n; };
  using enum E;
  struct a x = {4};
  return x.n + static_cast<int>(a) + static_cast<int>(b);
}

int main() {
  struct a x = {3};
  if (x.n != 3) return 1;
  E e = a;
  if (e != E::a) return 2;
  if (S().get() != 1) return 3;
  struct S::b y = {6};
  if (y.n != 6) return 4;
  if (block() != 5) return 5;
  return 0;
}
