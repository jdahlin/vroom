// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:microsoft_declspec] ([impl.clang] clang's pseudo-object): a
// property's read is a call of its get= function, an assignment to it a
// call of its put= function with the right operand (of that call's type).
struct SP1 { bool operator()() { return true; } };
struct SP2 {
  __declspec(property(get=GetV)) SP1 V;
  SP1 GetV() { return SP1(); }
};
void TestSP2() {
  SP2 sp2;
  bool b = sp2.V();
}
struct P {
  __declspec(property(get=G, put=S)) int V;
  int G() const { return 1; }
  void S(int);
};
int r(P *p) { return p->V + 1; }
int k;
void w(P &p) { p.V = k++; int y = 0; y = p.V; }
