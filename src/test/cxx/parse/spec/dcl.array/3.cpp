// [dcl.array] Example 3 (paragraph 8), work/spec/cxx-spec/dcl/dcl.array.md
// needs: P5
// status: annotated

extern int x[10];
struct S {
  static int y[10];
};

int x[];                // OK: bound is 10
int S::y[];             // OK: bound is 10

void f() {
  extern int x[];
  int i = sizeof(x);    // error: incomplete object type // semantic
}
