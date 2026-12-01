// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [temp.arg.nontype]/2: a pointer or reference parameter's argument is a
// converted constant expression, which has no other conversion for an object
// or function of the wrong type.
template <int *P> struct pointer {};
template <int &R> struct reference {};
template <void (*F)(int)> struct function {};
int object;
float other;
int array[3];
void takes_int(int);
void takes_float(float);
const int constant = 0;
pointer<&object> a;
pointer<array> b;
reference<object> c;
function<&takes_int> d;
pointer<&other> e;
reference<other> f;
function<takes_float> g;
pointer<constant> h;
reference<constant> i;
pointer<0> j;
pointer<42> k;
