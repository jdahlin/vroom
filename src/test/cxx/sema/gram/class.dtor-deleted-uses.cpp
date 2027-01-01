// [class.dtor]/6, [class.base.init]/12, [class.default.ctor]/2: a deleted
// destructor is used by a variable of the class, by a defaulted default
// constructor of a class with such a subobject, and by a user-provided
// constructor that would destroy such a subobject; vtest sema
// compares each verdict with clang's.
struct A { ~A() = delete; };
A g1; /*% error */
extern A g2;
struct Holder { A a; };
Holder h1; /*% error */
struct Derived : A {};
Derived d1; /*% error */
struct Plain { int x; };
Plain ok1;
struct C { C(); A a; };
C::C() {} /*% error */
struct E { A *p; E() {} };
E ok2;
struct Wrapped { Wrapped(); Plain p; };
Wrapped::Wrapped() {}
void f() {
  A a1; /*% error */
  static A a2; /*% error */
  Plain ok3;
}
