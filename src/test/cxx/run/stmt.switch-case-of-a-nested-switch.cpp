/* cxx-run-flags: -std=c++20 -fsema2 */
// [stmt.switch]: a case label belongs to the innermost switch: statements after a return that hold only a
// nested switch's are not reached, and the variables declared there have a place all the same
extern "C" int printf(const char *, ...);
struct T { int k; bool odd() const { return k & 1; } };
struct Entry { T t; long v; Entry() : t{}, v(0) {} Entry(T a, long b) : t(a), v(b) {} T type() const { return t; } };
int pop(Entry &e) { e = Entry(T{3}, 1); return 0; }
template <bool simd> int run(int l)
{
    switch (l) {
    case 0: {
        if constexpr (!simd) return 7;
        Entry e;
        if (pop(e)) return 2;
        bool ok;
        switch (l) { case 0: ok = e.type().odd(); break; default: ok = false; }
        int &r = l; const T &t = e.t;
        switch (r) { case 0: return ok + t.k; }
        return ok;
    }
    }
    return 0;
}
int dead(int l) { switch (l) { case 0: { return 1; int s = l; while (l) { switch (l) { case 0: return s; } } } case 5: return 9; } return 0; }
int main() { printf("%d %d %d %d %d\n", run<true>(0), run<false>(0), run<true>(1), dead(0), dead(5)); }
