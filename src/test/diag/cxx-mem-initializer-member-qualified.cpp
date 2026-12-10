/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording and location (clang: "member initializer 'm' does not name a non-static data member or base class") */
class A {
  int m;
public:
  A() : A::m(17) { }
  A(int);
};
class B : public A { public: B() : A(1) {} };
