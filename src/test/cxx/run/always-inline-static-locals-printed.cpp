// A function that is only ever inlined still defines its static locals: with
// internal linkage nothing else lowered it, and its tables were zeros (Skia's
// seed_shader: every gradient lost its position within a vector).
extern "C" int printf(const char *, ...);
#define ALWAYS __attribute__((always_inline))

ALWAYS static inline const float *before() { static constexpr float t[] = {0.5f, 1.5f}; return t; }
ALWAYS static inline const float *after();
const float *call_after() { return after(); }
ALWAYS static inline const float *after() { static constexpr float t[] = {2.5f, 3.5f}; return t; }

ALWAYS static inline int &counter() { static int n = 40; return n; }
int next() { return ++counter(); }
int again() { return ++counter(); }

int made = 0;
int make() { made++; return 7; }
ALWAYS static inline int guarded() { static int n = make(); return n; }

struct Noted { int v; Noted(int x) : v(x) {} ~Noted() { printf("destroyed %d\n", v); } };
ALWAYS static inline int with_destructor() { static Noted n(9); return n.v; }

ALWAYS static inline int inner() { static const int t[] = {1, 2, 3}; return t[made % 3]; }
ALWAYS static inline int outer() { static const int t[] = {10, 20, 30}; return t[made % 3] + inner(); }

namespace {
template <class T> struct Table {
    ALWAYS static T at(int i) { static const T t[] = {T(4), T(5), T(6)}; return t[i]; }
};
ALWAYS inline const char *name() { static const char *const names[] = {"zero", "one"}; return names[made]; }
}

int main()
{
    printf("%g %g %g %g\n", before()[0], before()[1], call_after()[0], call_after()[1]);
    printf("%d", next());
    printf(" %d", again());
    printf(" %d\n", next());
    printf("%d", guarded());
    printf(" %d %d\n", guarded(), made);
    printf("%d %d\n", outer(), with_destructor());
    printf("%d %g %s\n", Table<int>::at(made), Table<double>::at(2), name());
}
