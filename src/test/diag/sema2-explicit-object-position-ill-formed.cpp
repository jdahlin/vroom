/* diag-vxx-flags: -std=c++23 -fsema2 */
/* sema2: [dcl.fct]/6 (C++23): the explicit object parameter is the first one */
struct Y { void h(int, this Y s); };
struct Z { template <class T> void h(int, this T s); };
/* no parameter: an argument */
struct X { X(int, X *); X(); void f() { X x(int(1), this); } void g(this X, int); };
