// [class.access]/4, [enum.udecl]/1 (CWG2621): a using-enum-declaration that
// names its enumeration through a member alias template's specialization names
// that member with its access: a private one by a member and a friend of the
// class, a protected one in a class derived from the one that declares it, a
// public one anywhere.
enum class E { a = 3, b };

class X {
  template <class T> using A = T;
  friend int by_friend();

 public:
  struct Nested {
    using enum A<E>;
    static int get() { return static_cast<int>(a); }
  };
  static int by_member() {
    using enum A<E>;
    return static_cast<int>(b);
  }
};

class Base {
 protected:
  template <class T> using P = T;
};

class Derived : Base {
 public:
  using enum P<E>;
  static int get() { return static_cast<int>(b); }
};

class Open {
 public:
  template <class T> using A = T;
};

int by_friend() {
  using enum X::A<E>;
  return static_cast<int>(a);
}

namespace {
using enum Open::A<E>;
}

int main() {
  int sum = X::Nested::get() + X::by_member() + Derived::get() + by_friend() +
            static_cast<int>(a);
  return sum == 3 + 4 + 4 + 3 + 3 ? 0 : 1;
}
