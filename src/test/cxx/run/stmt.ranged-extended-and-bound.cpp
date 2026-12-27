// [stmt.ranged], [dcl.struct.bind], [class.temporary]/6: a range-based for
// over temporaries, braced lists and with structured bindings; conditions
// that declare objects with extended temporaries
namespace std {
template <class E> class initializer_list { const E *first; decltype(sizeof 0) count;
public: const E *data() { return first; } decltype(sizeof 0) size() { return count; } };
template <class E> const E *begin(initializer_list<E> l) { return l.data(); }
template <class E> const E *end(initializer_list<E> l) { return l.data() + l.size(); }
}
int alive;
struct T { int v; T(int v) : v(v) { alive++; } T(const T &o) : v(o.v) { alive++; } ~T() { alive--; } };
struct P { int a; T t; P(int a, T t) : a(a), t(t) {} P(const P &o) : a(o.a), t(o.t) {} };
struct Range { T t; int data[3]; int *begin() { return data; } int *end() { return data + 3; } };
Range make(int i) { return {T(i), {i, i + 1, i + 2}}; }
struct Holder { const T &r; };
template <class X> int total(X &x) { int s = 0; for (auto &[a, t] : x) s += a * t.v; return s; }

int plain(P (&ps)[2]) {
    int s = 0;
    for (const auto &[a, t] : ps) { if (a == 1) continue; s += a + t.v; }
    for (auto [a, t] : ps) { t.v = 100; if (a == 3) break; s += alive; }
    return s;
}
int main() {
    P ps[2] = {{1, T(2)}, {3, T(4)}};
    if (alive != 2) return 1;
    if (total(ps) != 14) return 2;
    if (plain(ps) != 7 + 3) return 3;
    if (alive != 2) return 4;
    int s = 0;
    for (int i : make(5)) { if (alive != 3) return 5; s += i; }
    if (s != 18 || alive != 2) return 6;
    for (const T &t : {T(1), T(2)}) s += t.v + alive;
    if (s != 18 + 3 + 8 || alive != 2) return 7;
    if (Holder h{T(9)}; h.r.v != 9 || alive != 3) return 8;
    if (alive != 2) return 9;
    int n = 3;
    while (int k = {n--}) s += k;
    if (s != 35) return 10;
    if (P p = {n, {5}}; int q = p.t.v) s += q;
    if (s != 40 || alive != 2) return 11;
    int arr[2][2] = {{1, 2}, {3, 4}};
    for (auto &[x, y] : arr) { x += y; }
    for (auto [x, y] : arr) s += x;
    if (s != 50) return 12;
    for (int i = 0; i < 2; i++) { const T &e = T(i); if (i) goto out; }
out:
    if (alive != 2) return 13;
    int st = ({ Holder h{T(3)}; h.r.v; });
    if (st != 3 || alive != 2) return 14;
    return 0;
}
