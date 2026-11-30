// [dcl.init.aggr] Example 5 (paragraph 9), work/spec/cxx-spec/dcl/dcl.init.aggr.md
// needs: P5
// status: annotated

struct S {
  int y[] = { 0 };          // error: non-static data member of incomplete type // syntax-error
};
