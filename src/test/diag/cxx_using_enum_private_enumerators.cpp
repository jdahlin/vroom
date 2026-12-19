//% flags -std=c++20
/* [namespace.udecl]/19, [enum.udecl]/3: an enumerator a class has by a
   using-enum-declaration or a using-declaration has the access of that
   declaration, whatever the access of its enumeration */
/* diag-differs: clang words it "'a' is a private member of 'S'" */
enum class E { a, b };
struct S {
private:
  using enum E;
};
struct T {
protected:
  using E::b;
};
struct U : S {
  int get() const { return static_cast<int>(a); }
};
auto x = S::a;
auto y = T::b;
