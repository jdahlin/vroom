/* [over.over]/1, [over.match.ctor]: an overloaded function's name as a
   constructor argument (a functional cast and a direct-initialization) is
   resolved by the chosen constructor's function pointer parameter (V8's
   torque Rule({...}, MakeBasicTypeExpression), overloaded in ast.h) */
using Action = int (*)(int *);
int make(const char *, int);
int make(int *p) { return *p + 1; }
int take(int n, Action a) { int v = n; return a(&v); }
struct R { Action a; explicit R(int, Action a) : a(a) {} };
int main() { int v = 3; R r(1, make); return take(3, make) == 4 && r.a(&v) == 4 ? 0 : 1; }
int make(const char *, int) { return 0; }
