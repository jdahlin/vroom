//% flags -std=c++20
/* [class.access.base]/5, [namespace.udecl]/19: an enumerator a class has by a
   using-enum-declaration is named in a derived class with the access its
   base's using-declaration and the base-specifiers give it; named through an
   object, the same */
/* diag-differs: clang words it "'a' is a private member of 'S'" */
enum E { a, b };
struct S {
  using enum E;
};
struct P : private S {};
struct Q : P {
  bool in_member() const { return a == b; }
};
bool through_class = P::a == b;
bool through_object(P p) { return p.a == b; }
struct Private {
private:
  using enum E;
};
bool through_object_private(Private p) { return p.a == b; }
