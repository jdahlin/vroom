// [dcl.mptr] Example 1 (paragraph 2), work/spec/cxx-spec/dcl/dcl.mptr.md
// needs: P5
// status: well-formed (as far as the example says)

struct X {
  void f(int);
  int a;
};
struct Y;

int X::* pmi = &X::a;
void (X::* pmf)(int) = &X::f;
double X::* pmd;
char Y::* pmc;
