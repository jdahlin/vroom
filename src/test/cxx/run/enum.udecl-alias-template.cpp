// [enum.udecl]/1 as CWG2621 amends it: the using-enum-declaration names its
// enumeration through a simple-template-id, an alias template's
// specialization, in a namespace, a class and a block, qualified or not.
enum class E { a = 3, b };
template <class T> using A = T;
template <class T, class U = int> using D = T;
template <class T> using C = const T;
template <class T> struct W {
  using type = T;
};
template <class T> using M = typename W<T>::type;
struct Holder {
  template <class T> using Alias = T;
};
namespace N {
enum class F { c = 7 };
template <class T> using Alias = T;
} // namespace N

namespace Plain {
using enum A<E>;
}
namespace WithDefault {
using enum D<E>;
}
namespace Const {
using enum C<E>;
}
namespace Member {
using enum Holder::Alias<E>;
}
namespace Through {
using enum M<E>;
}
namespace Qualified {
using enum N::Alias<N::F>;
}
struct S {
  using enum A<E>;
};

int main() {
  if (static_cast<int>(Plain::a) != 3) return 1;
  if (static_cast<int>(WithDefault::b) != 4) return 2;
  if (static_cast<int>(Const::a) != 3) return 3;
  if (static_cast<int>(Member::b) != 4) return 4;
  if (static_cast<int>(Through::a) != 3) return 5;
  if (static_cast<int>(Qualified::c) != 7) return 6;
  if (static_cast<int>(S::b) != 4) return 7;
  using enum A<E>;
  if (static_cast<int>(a) != 3) return 8;
  return 0;
}
