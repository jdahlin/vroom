/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.arg.nontype]/2, [expr.const]/10: a non-type template argument is
   a converted constant expression: no narrowing integral conversion (an
   explicit argument, a default argument, a class template's argument) and
   no floating-integral one; 255 fits */
template <unsigned char N> int f() { return N; }
template <unsigned char N = 256> int h() { return N; }
template <unsigned char N> struct A {};
template <int N> int g() { return N; }

int a = f<256>();
int b = h();
A<256> x;
A<255> y;
int c = f<255>();
int d = g<1.5>();
