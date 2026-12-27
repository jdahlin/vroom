// [namespace.udecl]/19: a using-declaration at namespace or block scope of an
// enumerator a class re-exported publicly makes a synonym that scope's member
// has the access of: the using-declaration checked the public binding, and a
// use of the name, qualified or not, checks nothing against the protected
// enumeration it came from.
struct B {
 protected:
  enum E { a = 3 };
};
struct D : B {
 public:
  using B::a;
};

namespace N {
using D::a;
}

static_assert(N::a == 3);

int block() {
  using D::a;
  return a;
}

int main() {
  using namespace N;
  return N::a + block() + D::a == 9 && a == 3 ? 0 : 1;
}
