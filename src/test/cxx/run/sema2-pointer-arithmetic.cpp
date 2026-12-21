/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.add] a pointer plus or minus an integer, the difference
   of two pointers, [expr.rel] and [expr.eq] comparisons of pointers and
   with a null pointer constant, [expr.sub] E1[E2] (either way round, a
   negative index), compound assignment of a pointer, and the same in
   function templates ([temp.inst]).  The exit status is the number of
   wrong values */
int g[5];
long count(const int *b, const int *e) { return e - b; }
int sum(int *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
template <class T> T total(const T *p, int n) { T s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
template <class T> void fill(T *p, int n, T v) { for (T *q = p; q != p + n; ++q) *q = v; }
int main() {
    int a[4];
    for (int i = 0; i < 4; i++) a[i] = i + 1;
    int wrong = 0;
    wrong += sum(a, 4) != 10;
    wrong += count(a, a + 4) != 4;
    int *p = a;
    p += 2;
    wrong += *p != 3;
    wrong += p[-1] != 2;
    wrong += 1[a] != 2;
    wrong += (p - 1 < p) != 1;
    wrong += p == 0;
    wrong += p == nullptr;
    long l[3];
    fill(l, 3, 7L);
    wrong += total(l, 3) != 21;
    fill(g, 5, 2);
    wrong += total(g, 5) != 10;
    wrong += &a[3] - &a[0] != 3;
    return wrong;
}
