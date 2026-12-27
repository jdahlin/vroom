// [namespace.udecl]/9, [enum.udecl]/2: a using-declaration and a
// using-enum-declaration are two declarations, even when the second one
// introduces the enumerator the first one did (clang takes them so, [impl.clang]),
// in either order and through a base class; where several declarations are
// allowed (a namespace, a block) either may repeat.
enum class E { a, b };

struct First {
  using E::a;
  using enum E;
};

struct Second {
  using enum E;
  using E::a;
};

struct Base {
  using enum E;
};

struct Derived : Base {
  using Base::a;
  using enum E;
};

namespace N {
using E::a;
using E::a;
using enum E;
using enum E;
}  // namespace N

int block() {
  using E::a;
  using E::a;
  using enum E;
  using enum E;
  return static_cast<int>(b);
}

int main() {
  if (static_cast<int>(First::a) != 0 || static_cast<int>(First::b) != 1)
    return 1;
  if (static_cast<int>(Second::b) != 1) return 2;
  if (static_cast<int>(Derived::a) != 0) return 3;
  if (static_cast<int>(N::b) != 1) return 4;
  if (block() != 1) return 5;
  return 0;
}
