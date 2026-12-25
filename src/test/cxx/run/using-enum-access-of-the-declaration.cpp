// [namespace.udecl]/19, [enum.udecl]/3: an enumerator a class has by a
// using-declaration or using-enum-declaration is its member with the access
// of that declaration there: a protected one is named in a derived class, a
// private one by a member and a friend, a public one anywhere.
enum class E { a, b };

struct S {
 protected:
  using E::a;
 private:
  using E::b;
  int member() const { return static_cast<int>(b); }
  friend int by_friend();
};

struct Open {
 public:
  using enum E;
};

struct Hidden {
 private:
  using enum E;
 public:
  int get() const { return static_cast<int>(a) + static_cast<int>(Hidden::b); }
};

struct Derived : Open {
  int get() const { return static_cast<int>(a); }
};

struct Heir : S {
 protected:
  int get() const { return static_cast<int>(a); }
};

int by_friend() { return static_cast<int>(S::a) + static_cast<int>(S::b); }

int main() {
  if (static_cast<int>(Open::b) != 1) return 1;
  if (Hidden().get() != 1) return 2;
  if (Derived().get() != 0) return 3;
  if (by_friend() != 1) return 4;
  return 0;
}
