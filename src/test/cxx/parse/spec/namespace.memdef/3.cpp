// [namespace.memdef] Example 3 (paragraph 3), work/spec/cxx-spec/dcl/namespace.memdef.md
// needs: P7
// status: annotated

// Assume f and g have not yet been declared.
void h(int);
template <class T> void f2(T);
namespace A {
  class X {
    friend void f(X);           // A::f(X) is a friend
    class Y {
      friend void g();          // A::g is a friend
      friend void h(int);       // A::h is a friend
                                // ::h not considered
      friend void f2<>(int);    // ::f2<>(int) is a friend
    };
  };

  // A::f, A::g and A::h are not visible here
  X x;
  void g() { f(x); }            // definition of A::g
  void f(X) { /* ... */ }       // definition of A::f
  void h(int) { /* ... */ }     // definition of A::h
  // A::f, A::g and A::h are visible here and known to be friends
}

using A::x;

void h() {
  A::f(x);
  A::X::f(x);                   // error: f is not a member of A::X // semantic
  A::X::Y::g();                 // error: g is not a member of A::X::Y // semantic
}
