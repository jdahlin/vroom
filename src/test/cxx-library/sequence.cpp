#include <deque>
#include <forward_list>
#include <list>
#include <stdexcept>
#include <string>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
unsigned seed = 1; int rnd(int n) { seed = seed * 1103515245 + 12345; return int((seed >> 16) % unsigned(n)); }
int alive;
struct T { int v; int *p; T(int v = 0) : v(v), p(new int(v)) { alive++; } T(const T &o) : v(o.v), p(new int(o.v)) { alive++; } T(T &&o) noexcept : v(o.v), p(o.p) { o.p = nullptr; alive++; } T &operator=(const T &o) { v = o.v; delete p; p = new int(v); return *this; } T &operator=(T &&o) noexcept { v = o.v; int *q = p; p = o.p; o.p = q; return *this; } ~T() { delete p; alive--; } bool operator==(const T &o) const { return v == o.v && *p == v; } bool operator<(const T &o) const { return v < o.v; } };
template <class T> struct Al { using value_type = T; int *n; Al(int *n) : n(n) {} template <class U> Al(const Al<U> &o) : n(o.n) {} T *allocate(std::size_t k) { *n += int(k); return std::allocator<T>().allocate(k); } void deallocate(T *p, std::size_t k) { *n -= int(k); std::allocator<T>().deallocate(p, k); } template <class U> bool operator==(const Al<U> &o) const { return n == o.n; } template <class U> bool operator!=(const Al<U> &o) const { return n != o.n; } };
template <class C> bool same(const C &c, const std::vector<T> &v) { if (c.size() != v.size()) return false; std::size_t i = 0; for (auto &x : c) if (!(x == v[i++])) return false; auto e = c.end(); while (i) if (!(*--e == v[--i])) return false; return e == c.begin(); }
template <class C> void churn(C c) {
    std::vector<T> v;
    for (int i = 0; i < 6000; i++) {
        const int n = int(v.size()), at = rnd(n + 1); auto ci = std::next(c.begin(), at); auto vi = v.begin() + at; T x(i);
        switch (rnd(n > 300 ? 12 : 9)) {
        case 0: case 1: c.push_back(x); v.push_back(x); break; case 2: case 3: c.push_front(x); v.insert(v.begin(), x); break; case 4: CHECK(*c.insert(ci, x) == x); v.insert(vi, x); break;
        case 5: { std::vector<T> in{1, 2, 3, i}; auto r = c.insert(ci, in.begin(), in.end()); CHECK(std::distance(c.begin(), r) == at); v.insert(vi, in.begin(), in.end()); break; }
        case 6: c.insert(ci, 3u, x); v.insert(vi, 3u, x); break; case 7: if (n) { c.pop_back(); v.pop_back(); } break; case 8: if (n) { c.pop_front(); v.erase(v.begin()); } break;
        default: { const int m = rnd(n - at + 1); auto r = c.erase(ci, std::next(c.begin(), at + m)); CHECK(std::distance(c.begin(), r) == at); v.erase(vi, vi + m); } }
        if (i % 17 == 0) { CHECK(same(c, v)); C d = c; CHECK(d == c && same(d, v)); C e = std::move(d); CHECK(d.empty() && e == c); d = e; e.push_back(1); CHECK(d == c && e != c && c < e); d.swap(e); CHECK(e == c); d = std::move(e); CHECK(d == c); } }
}
int main() {
    { churn(std::list<T>()); churn(std::deque<T>()); int n = 0; { churn(std::list<T, Al<T>>(Al<T>(&n))); churn(std::deque<T, Al<T>>(Al<T>(&n))); } CHECK(n == 0); } CHECK(alive == 0);
    { std::list<T> l, k; std::forward_list<T> f; for (int i = 0; i < 999; i++) { int x = rnd(100); l.push_back(x); f.push_front(x); } l.sort(); f.sort(); CHECK(std::distance(f.begin(), f.end()) == 999); auto p = l.begin(); for (auto &x : f) { CHECK(x == *p); if (p != l.begin()) CHECK(!(*p < *std::prev(p))); ++p; } l.unique(); f.unique(); CHECK(l.size() == 100 && std::distance(f.begin(), f.end()) == 100); l.reverse(); f.reverse(); CHECK(l.front().v == 99 && f.front().v == 99 && l.back().v == 0);
      l.remove_if([](const T &t) { return t.v % 2; }); CHECK(l.size() == 50); l.remove(l.front()); CHECK(l.size() == 49); k = l; l.splice(l.begin(), k, std::next(k.begin())); CHECK(l.size() == 50 && k.size() == 48 && l.front().v == 94); l.splice(l.end(), k); CHECK(k.empty() && l.size() == 98); l.splice(l.begin(), l, std::prev(l.end())); CHECK(l.front().v == 0 && l.size() == 98); std::list<T> a{1, 3, 5}, b{2, 3, 6}; a.merge(b); CHECK(a == std::list<T>({1, 2, 3, 3, 5, 6}) && b.empty());
      std::forward_list<T> x{1, 3, 5}, y{2, 3, 6}; x.merge(y); CHECK(x == std::forward_list<T>({1, 2, 3, 3, 5, 6})); x.erase_after(x.begin()); x.insert_after(x.before_begin(), 9); CHECK(x == std::forward_list<T>({9, 1, 3, 3, 5, 6})); x.remove(3); y = x; CHECK(y == x && std::distance(x.begin(), x.end()) == 4); x.splice_after(x.begin(), y); CHECK(y.empty()); x.resize(2); CHECK(x == std::forward_list<T>({9, 9})); x.assign(3, 7); CHECK(x.front().v == 7); }
    CHECK(alive == 0); std::list<int> li(3, 4); CHECK(li.size() == 3); li.assign({1, 2}); li.resize(5); CHECK(li.back() == 0 && li.size() == 5); li.emplace(li.begin(), 7); CHECK(*li.begin() == 7 && *li.rbegin() == 0);
    std::deque<int> q; long s = 0; for (int i = 0; i < 100000; i++) { q.push_back(i); if (i % 3) { s += q.front(); q.pop_front(); } } CHECK(q.size() == 33334 && q.front() == 66666 && q[5] == 66671 && q.at(33333) == 99999); try { q.at(33334); CHECK(false); } catch (const std::out_of_range &) {} auto it = q.begin(); CHECK(it[7] == 66673 && q.end() - it == 33334 && it + 3 < q.end() && *(q.rbegin() + 1) == 99998); std::deque<char> dc(1000, 'x'); CHECK(std::string(dc.begin(), dc.end()) == std::string(1000, 'x')); dc.shrink_to_fit(); dc.resize(3); CHECK(dc.size() == 3); std::deque<std::string> ds{"a", "b"}; ds.push_back(ds[0]); for (int i = 0; i < 100; i++) ds.push_back(ds.front()); CHECK(ds.back() == "a"); std::deque dd(ds.begin(), ds.end()); CHECK(dd == ds);
#if __cplusplus >= 202002L
    CHECK(std::erase(ds, "a") == 102 && ds.size() == 1 && std::erase_if(li, [](int i) { return i == 0; }) == 3); CHECK((dd <=> ds) < 0);
#endif
    return bad;
}
