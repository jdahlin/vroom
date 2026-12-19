//% flags -std=c++20
/* [enum.udecl]/2, [namespace.udecl]/9: a using-enum-declaration repeated in a
   class is a second using-declaration, also of an enumeration with no
   enumerators to introduce */
/* diag-differs: clang words it "redeclaration of using-enum declaration" */
enum class E {};
struct S {
  using enum E;
  using enum E;
};
