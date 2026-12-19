// [enum.udecl]/1: the elaborated-enum-specifier of a using-enum-declaration
// may name a typedef-name of an enumeration (CWG2621), a const-qualified one
// too, and /2 introduces the enumerators of that enumeration.
enum class E { a = 3, b };
using C = const E;
typedef E T;

namespace N {
using enum C;
}
namespace M {
using enum T;
}

int main() {
  if (static_cast<int>(N::a) != 3) return 1;
  if (static_cast<int>(M::b) != 4) return 2;
  using enum C;
  if (static_cast<int>(a) != 3) return 3;
  return 0;
}
