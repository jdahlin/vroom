/* [impl.clang] a namespace member's declarator-id qualified by its own
   namespace: clang's -Wextra-qualification warning, and the declaration
   is taken as qualified (one that declares nothing new is an error) */
namespace N {
  extern int a;
  void f();
  struct S;
  int N::a = 0;
  void N::f() {}
  struct N::S {};
  void N::g();
}
