#include <algorithm>
#include <array>
#include <limits>
#include <numeric>
#include <vector>
#include <string>
extern "C" int printf(const char *, ...);
int bad; 
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
static unsigned rnd() { static unsigned x = 1; return x = x * 1664525u + 1013904223u, x >> 7; }
struct S { int k; std::string s; bool operator<(const S &o) const { return k < o.k; } };
template <class T> void sorts(int n, unsigned mod) {
    std::vector<T> v; for (int i = 0; i < n; i++) v.push_back(T(rnd() % mod));
    auto a = v, b = v, c = v, d = v;
    std::sort(a.begin(), a.end()); CHECK(std::is_sorted(a.begin(), a.end()) && std::is_permutation(a.begin(), a.end(), v.begin()));
    std::sort(b.begin(), b.end(), [](T x, T y) { return x > y; }); std::reverse(b.begin(), b.end()); CHECK(a == b);
    std::stable_sort(c.begin(), c.end()); CHECK(a == c);
    if (n) { auto k = rnd() % n; std::nth_element(d.begin(), d.begin() + k, d.end(), [](T x, T y) { return x < y; }); CHECK(d[k] == a[k]);
      for (int i = 0; i < n; i++) CHECK(i < (int)k ? !(a[k] < d[i]) : !(d[i] < a[k]));
      d = v; std::partial_sort(d.begin(), d.begin() + k, d.end()); CHECK(std::equal(d.begin(), d.begin() + k, a.begin())); }
}
int main() {
    for (int n : {0, 1, 2, 3, 24, 25, 26, 100, 1000, 3000}) for (unsigned m : {1u, 2u, 10u, 1000000u}) { sorts<int>(n, m); sorts<double>(n, m); sorts<unsigned char>(n, m); }
    for (int n : {0, 1, 30, 500, 2000}) for (int m : {1, 7, 100000}) {
        std::vector<S> v; for (int i = 0; i < n; i++) v.push_back({int(rnd() % m), std::to_string(i) + "a long enough string"});
        auto w = v; std::sort(v.begin(), v.end()); CHECK(std::is_sorted(v.begin(), v.end()));
        std::stable_sort(w.begin(), w.end()); for (int i = 1; i < n; i++) CHECK(w[i-1].k < w[i].k || (w[i-1].k == w[i].k && std::stoi(w[i-1].s) < std::stoi(w[i].s)));
        std::make_heap(v.begin(), v.end()); CHECK(std::is_heap(v.begin(), v.end())); if (n) { std::pop_heap(v.begin(), v.end()); CHECK(std::is_heap(v.begin(), v.end() - 1)); }
        auto p = std::stable_partition(w.begin(), w.end(), [](const S &s) { return s.k % 2; }); CHECK(std::is_partitioned(w.begin(), w.end(), [](const S &s) { return s.k % 2; })); (void)p;
    }
    static_assert(std::numeric_limits<int>::max() == 2147483647 && std::numeric_limits<int>::min() == -2147483647 - 1 && std::numeric_limits<unsigned char>::max() == 255 && std::numeric_limits<long>::digits10 == 18);
    static_assert(std::numeric_limits<double>::infinity() > 1e308 && std::numeric_limits<float>::max_digits10 == 9 && std::numeric_limits<signed char>::min() == -128);
    std::array a{3, 1, 2}; std::sort(a.begin(), a.end()); CHECK(a == std::array<int,3>{1, 2, 3}); auto [x, y, z] = a; CHECK(x + y + z == 6);
    CHECK(std::gcd(12, -18) == 6 && std::lcm(4, 6L) == 12 && std::min({3, 1, 2}) == 1 && std::max(1, 2) == 2 && std::clamp(5, 1, 3) == 3);
    std::vector<int> v{1, 1, 2, 3, 3, 3, 4}, o; v.erase(std::unique(v.begin(), v.end()), v.end()); CHECK(v == std::vector<int>{1, 2, 3, 4});
    std::rotate(v.begin(), v.begin() + 1, v.end()); CHECK(v == std::vector<int>{2, 3, 4, 1}); do {} while (std::next_permutation(v.begin(), v.end())); CHECK(std::is_sorted(v.begin(), v.end()));
    CHECK(std::accumulate(v.begin(), v.end(), 0) == 10); auto m = std::minmax_element(v.begin(), v.end()); CHECK(*m.first == 1 && *m.second == 4);
    int s[] = {1, 2, 3}; auto it = std::search(v.begin(), v.end(), s + 1, s + 3); CHECK(it == v.begin() + 1); CHECK(std::search_n(v.begin(), v.end(), 1, 3) == v.begin() + 2);
    return bad;
}
