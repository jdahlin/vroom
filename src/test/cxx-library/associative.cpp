#include <stdexcept>
#include <tuple>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
template <class T> struct Al { using value_type = T; int *n; Al(int *n) : n(n) {} template <class U> Al(const Al<U> &o) : n(o.n) {} T *allocate(std::size_t k) { *n += int(k); return std::allocator<T>().allocate(k); } void deallocate(T *p, std::size_t k) { *n -= int(k); std::allocator<T>().deallocate(p, k); } template <class U> bool operator==(const Al<U> &o) const { return n == o.n; } template <class U> bool operator!=(const Al<U> &o) const { return n != o.n; } };
int alive, throw_at = -1;
struct T { int v; T(int v = 0) : v(v) { if (throw_at == v) throw v; alive++; } T(const T &o) : v(o.v) { alive++; } ~T() { alive--; } bool operator==(const T &o) const { return v == o.v; } bool operator<(const T &o) const { return v < o.v; } };
struct H { using is_transparent = void; std::size_t operator()(std::string_view s) const { return std::hash<std::string_view>()(s); } };
template <> struct std::hash<T> { std::size_t operator()(const T &t) const { return std::size_t(t.v % 7); } };
unsigned seed = 1; int rnd(int n) { seed = seed * 1103515245 + 12345; return int((seed >> 16) % unsigned(n)); }
template <class M> bool sorted(const M &m) { std::size_t n = 0; auto p = m.begin(); for (auto i = m.begin(); i != m.end(); ++i, ++n) if (n && !(*p++ < *i)) return false; auto r = m.end(); while (n) { --r; --n; } return r == m.begin(); }
template <class S> void churn(S s) {
    std::vector<char> in(500); std::size_t n = 0;
    for (int i = 0; i < 20000; i++) { int k = rnd(500); if (rnd(2)) { bool ins = s.insert(k).second; CHECK(ins == !in[std::size_t(k)]); n += ins; in[std::size_t(k)] = 1; } else { std::size_t e = s.erase(k); CHECK(e == std::size_t(in[std::size_t(k)])); n -= e; in[std::size_t(k)] = 0; }
        if (i % 997 == 0) { std::size_t c = 0; for (auto &x : s) { c++; CHECK(in[std::size_t(x.v)]); } CHECK(c == n && s.size() == n); for (int j = 0; j < 500; j++) CHECK(s.count(j) == std::size_t(in[std::size_t(j)])); S copy = s; CHECK(copy == s); S moved = std::move(copy); CHECK(copy.empty() && moved == s); copy = moved; CHECK(copy == s); moved.insert(1000); CHECK(!(moved == s)); } }
    CHECK(std::size_t(alive) >= n);
}
int main() {
    { churn(std::set<T>()); churn(std::unordered_set<T>()); int n = 0; { churn(std::set<T, std::less<T>, Al<T>>(Al<T>(&n))); churn(std::unordered_set<T, std::hash<T>, std::equal_to<T>, Al<T>>(Al<T>(&n))); } CHECK(n == 0); } CHECK(alive == 0);
    { std::set<T> s; for (int i = 0; i < 1000; i++) s.insert(s.end(), i); CHECK(sorted(s)); for (int i = 0; i < 1000; i += 2) s.erase(i); CHECK(sorted(s) && s.size() == 500 && s.lower_bound(4)->v == 5 && s.upper_bound(5)->v == 7 && s.rbegin()->v == 999); }
    std::map<std::string, int> m{{"b", 2}, {"a", 1}, {"c", 3}}; CHECK(m.size() == 3 && m.begin()->first == "a" && m["b"] == 2 && m["z"] == 0 && m.size() == 4 && m.at("c") == 3); try { m.at("q"); CHECK(false); } catch (const std::out_of_range &) {}
    m["z"]++; CHECK(m.erase("z") == 1 && m.find("z") == m.end()); auto r = m.emplace("d", 4); CHECK(r.second && r.first->second == 4 && !m.emplace("d", 5).second); CHECK(!m.try_emplace("d", 9).second && m.insert_or_assign("d", 9).first->second == 9); CHECK(m.insert({"e", 1}).second && m.insert(std::make_pair("f", 1)).second);
    for (auto &[k, v] : m) v += int(k.size()); CHECK(m["a"] == 2); std::map<std::string, int> m2 = m; CHECK(m == m2 && !(m < m2) && m <= m2); m2["a"] = 9; CHECK(m != m2 && m < m2); std::swap(m, m2); CHECK(m["a"] == 9); auto it = m.cbegin(); std::map<std::string, int>::const_iterator ci = m.begin(); CHECK(it == ci && ci == m.begin() && m.begin() == ci);
    auto h = m.extract("a"); CHECK(h && h.key() == "a" && m.size() == 5); h.key() = "zz"; CHECK(m.insert(std::move(h)).inserted && m.at("zz") == 9 && !h); m2.merge(m); CHECK(m2.count("zz") == 1 && m.size() == 5); m.clear(); CHECK(m.empty() && m.begin() == m.end());
    std::map<int, std::vector<int>> mv; mv[3].push_back(1); mv[3].push_back(2); CHECK(mv[3].size() == 2);
    std::multimap<int, char> mm{{1, 'a'}, {2, 'b'}, {1, 'c'}, {1, 'd'}}; CHECK(mm.count(1) == 3); std::string o; for (auto p = mm.equal_range(1); p.first != p.second; ++p.first) o += p.first->second; CHECK(o == "acd"); mm.emplace_hint(mm.lower_bound(1), 1, 'x'); CHECK(mm.begin()->second == 'x' && mm.erase(1) == 4 && mm.size() == 1);
    std::set<std::string, std::less<>> ts{"x", "yy"}; CHECK(ts.find(std::string_view("yy")) != ts.end() && ts.count("x") == 1 && ts.contains("x")); std::set<int, std::greater<int>> gs{1, 3, 2}; CHECK(*gs.begin() == 3); std::set cs{3, 1, 2}; static_assert(std::is_same_v<decltype(cs), std::set<int>>); std::map cm{std::pair{1, 2.0}}; static_assert(std::is_same_v<decltype(cm), std::map<int, double>>);
    throw_at = 77; try { std::map<int, T> x; x[1]; x.try_emplace(2, 77); CHECK(false); } catch (int) {} try { std::unordered_map<int, T> x; x[1]; x.emplace(2, 77); CHECK(false); } catch (int) {} CHECK(alive == 0); throw_at = -1;
    std::unordered_map<std::string, int> u{{"one", 1}, {"two", 2}}; CHECK(u.size() == 2 && u["one"] == 1 && u.at("two") == 2 && u.find("x") == u.end()); for (int i = 0; i < 5000; i++) u[std::to_string(i)] = i; long sum = 0; for (auto &[k, v] : u) sum += v; CHECK(sum == 5000L * 4999 / 2 + 3 && u.load_factor() <= 1.f); for (int i = 0; i < 5000; i++) CHECK(u.at(std::to_string(i)) == i); auto u2 = u; CHECK(u2 == u); u2["0"] = 1; CHECK(u2 != u); for (auto i = u.begin(); i != u.end();) i = i->second % 2 ? u.erase(i) : std::next(i); CHECK(u.size() == 2501);
    std::size_t c = 0; for (std::size_t b = 0; b < u.bucket_count(); b++) { c += u.bucket_size(b); for (auto i = u.begin(b); i != u.end(b); ++i) CHECK(u.bucket(i->first) == b); } CHECK(c == u.size()); u.reserve(100000); CHECK(u.bucket_count() >= 100000 && u["10"] == 10); u.max_load_factor(4); u.rehash(0); CHECK(u.bucket_count() < 5000 && u.size() == 2501);
    std::unordered_multiset<T> um; for (int i = 0; i < 300; i++) um.insert(i % 30); CHECK(um.count(3) == 10); um.rehash(1000); CHECK(um.count(3) == 10 && um.erase(3) == 10 && um.size() == 290); auto um2 = um; CHECK(um == um2 && std::distance(um.equal_range(4).first, um.equal_range(4).second) == 10); um.insert(99); um2.insert(98); CHECK(!(um == um2)); auto uh = um.extract(99); CHECK(uh.value() == 99); um2.insert(std::move(uh)); CHECK(um2.size() == 292);
    std::unordered_set<std::string, H, std::equal_to<>> us{"abc"}; CHECK(us.contains(std::string_view("abc")) && us.find("x") == us.end()); enum class E { a, b }; std::unordered_map<E, int> ue; ue[E::b] = 2; CHECK(ue.count(E::a) == 0 && ue[E::b] == 2); std::unordered_map<int, int> uv(ue.size()); uv.insert({1, 2}); uv.emplace(std::piecewise_construct, std::forward_as_tuple(4), std::forward_as_tuple(5)); CHECK(uv[4] == 5);
    um.clear(); um2.clear(); CHECK(alive == 0);
#if __cplusplus >= 202002L
    CHECK(std::erase_if(u, [](auto &p) { return p.second > 10; }) > 0 && u.size() == 7); CHECK((m <=> m2) < 0);
#endif
    return bad;
}
