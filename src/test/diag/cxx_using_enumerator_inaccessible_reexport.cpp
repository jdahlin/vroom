//% flags -std=c++20
/* [namespace.udecl]/17: "all members of the set of introduced declarations
   shall be accessible": a derived class's using-declaration of an enumerator
   its base made private (by a using-enum-declaration or by a
   using-declaration) is ill-formed */
/* diag-differs: clang words it "'a' is a private member of 'B'" */
enum class E { a, b };
class B {
  using enum E;
};
struct D : B {
  using B::a;
};
class C {
  using E::b;
};
struct F : C {
  using C::b;
};
