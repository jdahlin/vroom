//% flags -std=c++20
/* [class.member.lookup]/6, [class.access.base]/5: the enumerator two bases
   introduce is one; [impl.clang] the access is that of the binding of the
   first base that has it, so a private using-enum-declaration in the first
   base makes the name inaccessible whatever the second base's is */
/* diag-differs: clang words it "'a' is a private member of 'A'" */
enum class E { a };
class A {
  using enum E;
};
struct B {
  using enum E;
};
struct D : A, B {};
auto x = D::a;
struct F : B, A {};
auto y = F::a;
