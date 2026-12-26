/* cxx-run-requires: os!=windows */
/* (a name that is refused there) */
// [temp.arg.nontype]/2, [expr.const]/10: an address argument converted to
// the parameter's type by a qualification or function pointer conversion;
// the symbols are clang's.
extern "C" int printf(const char *, ...);

int g = 3;
const int cg = 4;
int a[3] = {5, 6, 7};
int *p = &g;
void nf() noexcept { printf("nf\n"); }
struct S {
    static int s;
};
int S::s = 8;

template <const int &R> int r() { return R; }
template <const int *P> int ptr() { return *P; }
template <int *const *P> int pp() { return **P; }
template <const int (&A)[3]> int ar() { return A[1]; }
template <const int (*A)[3]> int ap() { return (*A)[2]; }
template <void (&F)()> void fr() { F(); }
template <void (*F)()> void fp() { F(); }
template <const volatile int &...R> int rr() { return (0 + ... + R); }
template <class T, const T &R> int dep() { return R; }
template <const int &R> struct C {
    static int f() { return R; }
};
int m[2][3] = {{1, 2, 3}, {4, 5, 6}};
template <int (*P)[3]> int row() { return (*P)[1]; }
int pick(const int *) { return 1; }
int pick(int *) { return 2; }
template <const int *P> int which() { return pick(P); }

int main()
{
    printf("%d %d %d\n", r<g>(), r<cg>(), r<S::s>());
    printf("%d %d %d %d %d\n", ptr<&g>(), ptr<a>(), pp<&p>(), ar<a>(), ap<&a>());
    fr<nf>();
    fp<nf>();
    fp<&nf>();
    printf("%d %d %d\n", rr<g, g>(), dep<const int, g>(), dep<int, g>());
    printf("%d %d %d\n", C<g>::f(), C<S::s>::f(), which<&g>());
    printf("%d\n", row<m>());
}
