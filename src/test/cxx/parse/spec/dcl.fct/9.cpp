// [dcl.fct] Example 9 (paragraph 21), work/spec/cxx-spec/dcl/dcl.fct.md
// needs: P7
// status: well-formed (as far as the example says)

template<typename... T> void f(T (* ...t)(int, int));

int add(int, int);
float subtract(int, int);

void g() {
  f(add, subtract);
}
