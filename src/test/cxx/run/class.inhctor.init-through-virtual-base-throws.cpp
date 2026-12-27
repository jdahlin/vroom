/* cxx-run-flags: -fexceptions */
/* [class.inhctor.init]/1: a constructor inherited through two classes with a virtual base class, and what is
   destroyed when the base, or a member of the second class, throws */
extern "C" int printf(const char *, ...);
struct T { T() {} T(const T &) { printf("copy "); } ~T() { printf("~T "); } };
struct M { ~M() { printf("~M "); } };
struct A { A(T, int i) { printf("A "); if (i == 1) throw 1; } ~A() { printf("~A "); } };
struct B : A { using A::A; M m; ~B() { printf("~B "); } };
struct X { X() { if (f) throw 2; } static int f; }; int X::f;
struct V1 : virtual B { using B::B; M m; X x; ~V1() { printf("~V1 "); } };
struct V2 : virtual B { using B::B; M m; ~V2() { printf("~V2 "); } };
struct D : V1, V2 { using V1::V1; using V2::V2; };
int main() { for (int i = 0; i < 3; i++) { X::f = i == 2; try { D d(T(), i); printf("ok "); } catch (int e) { printf("caught %d", e); } printf("\n"); } }
