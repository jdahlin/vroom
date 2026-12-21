/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: unnamed classes ([class.pre]/1), named for linkage by a typedef
   ([dcl.typedef]/9: _Z3useP1M, _ZNK1P3getEv), as a member's and a local
   variable's type, and unions aggregate-initialized ([dcl.init.aggr]/5,
   /19: the first member, or the one with a default member initializer) */
typedef struct { int c; union { unsigned w; char b[4]; } v; } M;
typedef struct { int x; int get() const { return x; } } P;
int use(M *m) { return m->c + m->v.b[0]; }
struct Outer { struct { int i; } in; union { int u; } un; };
union U { int i; char c[4]; };
union V { int i; long l = 7; };
int f() { U u = {5}; V v{}; U z{}; return u.i + (int)v.l + z.i; }
int main() {
    M m = {3, {0}};
    m.v.w = 0;
    P p = {4};
    Outer o{};
    o.in.i = 5;
    struct { int k; } local = {6};
    return use(&m) + p.get() + o.in.i + local.k - 18 + f() - 12;
}
