/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.fct.default]: default arguments of functions, redeclarations,
   members (a complete-class context, [class.mem]/7), constructors,
   function templates and class templates' members, evaluated at each
   call */
int calls;
int next() { return ++calls; }
int add(int a, int b = 10, int c = 100);
int add(int a, int b, int c) { return a + b + c; }
int redeclared(int a, int b = 2);
int redeclared(int a = 1, int b);
int redeclared(int a, int b) { return a * 10 + b; }
int counted(int a = next()) { return a; }
struct S {
    int v;
    S(int x = seven) : v(x) {}
    int get(int plus = seven) const { return v + plus; }
    int late(int a = seven) const;
    static const int seven = 7;
};
int S::late(int a) const { return v + a; }
int taken(S s = S()) { return s.v; }
template<class T> T twice(T x, int by = 2) { return x * by; }
template<class T> T made(T x = T()) { return x + 1; }
template<class T> struct B {
    typedef int size_type;
    T value;
    B(T v = T()) : value(v) {}
    size_type find(T x, size_type from = 3) const;
    T sum(T a = T(), T b = T(5)) const { return a + b + value; }
};
template<class T> typename B<T>::size_type B<T>::find(T x, size_type from) const
{ return int(x) + from; }
int main() {
    if (add(1) != 111 || add(1, 2) != 103 || add(1, 2, 3) != 6) return 1;
    if (redeclared() != 12 || redeclared(3) != 32) return 2;
    if (counted() != 1 || counted() != 2 || counted(9) != 9) return 3;
    S s;
    if (s.v != 7 || s.get() != 14 || s.late() != 14 || s.get(1) != 8) return 4;
    if (taken() != 7 || taken() != 7) return 5;
    if (twice(4) != 8 || twice(4, 3) != 12) return 6;
    if (made<int>() != 1 || made(4) != 5) return 7;
    B<long> b;
    if (b.value != 0 || b.find(2) != 5 || b.find(2, 1) != 3) return 8;
    if (b.sum() != 5 || b.sum(1) != 6 || b.sum(1, 2) != 3) return 9;
    return 0;
}
