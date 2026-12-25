/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.bit]: ill-formed unnamed bit-fields, and those of templates once
   their widths and types are known */
struct A { float : 3; };
struct B { int : -1; };
struct C { int : 0 = 1; };
template <int N> struct D { int : N; };
D<-2> d;
template <class T> struct E { T : 2; };
E<float> e;
template <int N> struct F { int f : N; };
F<0> f;
