template <class T> struct M { M(T *); };
template <class T> struct A { A(M<T>); };
struct S { int *data; };
template <class T> void f(S s) { A<T> a(M<T>(s.data)); }
void g(S s) { A<int> a(M<int>(s.data)); }
