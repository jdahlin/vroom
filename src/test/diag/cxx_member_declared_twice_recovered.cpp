/* [class.mem]/5: a member declared twice in the member-specification is
   an error; [impl.clang] the second declaration is dropped and the class
   stays usable */
/* diag-differs: clang adds a note at the first declaration */
struct A {
  void k(int) {}
  void k(int) {}
};
struct B : A { void k(int) {} };
struct C { int y; int y = 1; };
C c;
int x = undeclared;
