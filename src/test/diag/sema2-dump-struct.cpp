/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [ext:clang_builtin_functions] __builtin_dump_struct: its arguments, and
   the printing function's call when it is ill-formed */
int printf(const char *, ...);
struct S { int k; };
class Incomplete;
struct P { void print(const char *, ...); };
void f(S s, int i) {
  __builtin_dump_struct();
  __builtin_dump_struct(&s);
  __builtin_dump_struct(s, printf);
  __builtin_dump_struct(&i, printf);
  __builtin_dump_struct(&s, 2);
  __builtin_dump_struct(&s, printf, 1);
  __builtin_dump_struct(&s, s);
  __builtin_dump_struct((Incomplete *)nullptr, printf);
}
template <class T> void g(T *t) { __builtin_dump_struct(t, printf); }
template void g(S *);
template void g(int *);

/* evaluated */
struct B { int p; struct { int a1, a2; }; union { int a3; }; struct { int m; } c; int &&r; };
template <class... T> constexpr void count(int &out, const char *, T...) { out++; }
constexpr int calls(const B &b) { int n = 0; __builtin_dump_struct(&b, count, n); return n; }
static_assert(calls(B{1, 2, 3, 4, 5, 6}) == 12);

/* [dcl.init.aggr]/1, [impl.clang]: an indirect virtual base too */
struct VB { int v; };
struct Base : virtual VB { long l; };
struct A : Base { int x; };
static_assert(!__is_aggregate(A));
