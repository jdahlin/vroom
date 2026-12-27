// [basic.scope.hiding]/2, [namespace.udecl]/12: a class declared before a
// using-declaration that brings an enumerator of its name into the scope is
// the class a later definition defines (the name `A` is the enumerator, `struct
// A` the class).
namespace N {
enum E { A = 7 };
}

struct A;
using N::A;
struct A {
  int x;
};

int main() {
  struct A v = {3};
  return v.x == 3 && A == 7 ? 0 : 1;
}
