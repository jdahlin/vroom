// [dcl.fct] Example 3 (paragraph 7), work/spec/cxx-spec/dcl/dcl.fct.md
// needs: P5
// status: well-formed (as far as the example says)

typedef void F();
struct S {
  const F f;        // OK: equivalent to: void f();
};
