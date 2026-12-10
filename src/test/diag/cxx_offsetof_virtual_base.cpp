/* [ext:gnu_offsetof] a field of a virtual base has no fixed offset */
/* diag-differs: clang words it "invalid application of 'offsetof' to a field of a virtual base" and warns on the non-POD type */
struct Base { int Field; };
struct Derived : virtual Base {
  void Fun() { (void)__builtin_offsetof(Derived, Field); }
};
