//% flags -std=c++20
/* [namespace.udecl]/9: a using-declarator of an enumerator repeated in a
   class, after a using-enum-declaration that introduced it: the using-enum is
   one declaration and each using-declarator another, so only the second
   using-declarator repeats */
/* diag-differs: clang words it "redeclaration of using declaration" */
enum class E { a, b };
struct S {
  using enum E;
  using E::a;
  using E::a;
};
