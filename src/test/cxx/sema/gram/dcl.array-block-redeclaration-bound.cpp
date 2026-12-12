// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.array]/8: a block's declaration of a namespace's array variable
// that omits or gives the major bound: the name has that type in the
// block; an omitted bound is the one an earlier declaration of the block
// gave; a bound one block gives is the variable's ([basic.link]/11).
namespace N {
int x[10];
void f() {
  extern int x[];
  (void)sizeof(x); // expected-error {{invalid application of 'sizeof' to an incomplete type 'int[]'}}
}
int g() { return sizeof(x); }
extern int y[];
int h() {
  extern int y[4];
  extern int y[];
  return sizeof(y);
}
int k() { return sizeof(N::x); }
extern int z[];
void f1() { extern int z[2]; } // expected-note {{previous}}
void f2() { extern int z[3]; } // expected-error {{different type: 'int[3]' vs 'int[2]'}}
} // namespace N
