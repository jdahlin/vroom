// [dcl.ambig.res] Example 3 (paragraph 3), work/spec/cxx-spec/dcl/dcl.ambig.res.md
// needs: P5
// status: annotated

class C { };
void f(int(C)) { }              // void f(int(*fp)(C c)) { }
                                // not: void f(int C) { }

int g(C);

void foo() {
  f(1);                         // error: cannot convert 1 to function pointer // semantic
  f(g);                         // OK
}
