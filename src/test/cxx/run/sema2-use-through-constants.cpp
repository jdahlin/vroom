/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/4: functions named by constants, default arguments, member
   initializers and template arguments of a template's definition are used by
   its instantiation */
template <int N> int plus(int n) { return n + N; }
struct S { int (*p)(int); };
template <S s> struct Obj { static int to() { return s.p(0); } };
template <const S *s> struct Ptr { static int to() { return s->p(0); } };
template <class T> struct G { static constexpr S inner{plus<3>}; static int (*q)(int); };
template <class T> int (*G<T>::q)(int) = &plus<4>;
template <class T> constexpr S v{&plus<5>};
template <class T> int f() { return 1 + Ptr<&G<int>::inner>::to() + G<int>::q(0) + v<int>.p(0) + v<T>.p(0); }
struct Base { int n; Base(int (*p)(int) = plus<6>) : n(p(0)) {} };
template <class T> struct D : Base { int m = plus<7>(0); D() {} D(int) : Base(&plus<8>), m(plus<9>(0)) {} };
template <class T> int g() { D<int> a; D<T> b(1); static int s = plus<10>(0); return a.n + a.m + b.n + b.m + s; }
int main() { return f<char>() + g<char>() - 1 - 3 - 4 - 5 - 5 - 6 - 7 - 8 - 9 - 10; }
