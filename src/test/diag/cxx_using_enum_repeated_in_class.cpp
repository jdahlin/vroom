//% flags -std=c++20
/* [enum.udecl]/2, [namespace.udecl]/9: a using-enum-declaration is a
   using-declaration for each enumerator, which a class does not allow twice */
/* diag-differs: clang words it "redeclaration of using-enum declaration" */
struct S {
  enum class E { a };
  using enum E;
  using enum E;
};
