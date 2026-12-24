/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
void in_default(int x = ({ 1; }));
auto lambda = [](int x = ({ 1; })) { return x; };
int file = ({ 1; });
struct S { int m; int d = ({ 1; }); S() : m(({ 2; })) {} };
/* its type is each instantiation's */
template <class T> void f() { decltype(({})) x; }
template void f<int>();
template <class T> T value();
template <class T> void g() { decltype(value<T>()) x; }
template void g<void>();
