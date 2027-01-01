#include <algorithm>
#include <bitset>
#include <functional>
#include <list>
#include <queue>
#include <stack>
#include <stdexcept>
#include <string>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
unsigned seed = 1; int rnd(int n) { seed = seed * 1103515245 + 12345; return int((seed >> 16) % unsigned(n)); }
constexpr std::bitset<70> cb(5); static_assert(cb[0] && !cb[1] && cb[2] && cb.size() == 70);
int main() {
    std::vector<bool> v; std::vector<char> w; for (int i = 0; i < 4000; i++) { const int n = int(v.size()), at = rnd(n + 1); const bool b = rnd(2); switch (rnd(n > 500 ? 7 : 5)) { case 0: case 1: v.push_back(b); w.push_back(b); break; case 2: v.insert(v.begin() + at, b); w.insert(w.begin() + at, b); break; case 3: v.insert(v.begin() + at, 70u, b); w.insert(w.begin() + at, 70u, b); break; case 4: { bool in[] = {true, false, b, true}; v.insert(v.begin() + at, in, in + 4); w.insert(w.begin() + at, in, in + 4); break; }
        default: { int m = rnd(n - at + 1); CHECK(v.erase(v.begin() + at, v.begin() + at + m) - v.begin() == at); w.erase(w.begin() + at, w.begin() + at + m); } }
        if (i % 31 == 0) { CHECK(v.size() == w.size()); CHECK(std::equal(v.begin(), v.end(), w.begin())); auto u = v; CHECK(u == v); u.flip(); if (!v.empty()) CHECK(u != v && u[0] == !v[0]); u.flip(); CHECK(u == v && std::hash<std::vector<bool>>()(u) == std::hash<std::vector<bool>>()(v)); } }
    std::vector<bool> x(100, true), y; x[3] = false; y = std::move(x); CHECK(y.size() == 100 && !y[3] && y[4] && std::count(y.begin(), y.end(), true) == 99); y.resize(130); CHECK(!y[129] && y[99] && !y.at(100)); for (auto &&b : y) b = true; CHECK(y.back()); swap(y[0], y[1]); std::sort(w.begin(), w.end()); y.assign(3, false); CHECK(y == std::vector<bool>({false, false, false}) && y.front() == false); const auto &cy = y; CHECK(!cy[0] && !*cy.begin()); try { y.at(3); CHECK(false); } catch (const std::out_of_range &) {}
    std::bitset<100> a("1011"), b; CHECK(a.count() == 3 && a[0] && a[1] && !a[2] && a.test(3)); b = a << 90; CHECK(b.count() == 3 && b[90] && b >> 90 == a && (a << 98).count() == 2 && (~a).count() == 97 && (a | b).count() == 6 && (a & b).none()); b.set(); CHECK(b.all()); b.reset(5); CHECK(!b.all() && b.any()); b.flip(5); CHECK(b.all()); try { a.test(100); CHECK(false); } catch (const std::out_of_range &) {} try { b.to_ullong(); CHECK(false); } catch (const std::overflow_error &) {} CHECK(a.to_ulong() == 11 && std::bitset<5>(a.to_ulong()).to_string() == "01011" && std::bitset<64>(~0ull).count() == 64); try { std::bitset<4> z("012"); CHECK(false); } catch (const std::invalid_argument &) {}
    std::bitset<8> e(std::string("xx11"), 2); CHECK(e.to_ulong() == 3 && e != std::bitset<8>()); a[7] = a[0]; CHECK(a[7] && std::hash<std::bitset<100>>()(a) != std::hash<std::bitset<100>>()(b));
    std::queue<int> q; q.push(1); q.emplace(2); CHECK(q.front() == 1 && q.back() == 2 && q.size() == 2); q.pop(); CHECK(q.front() == 2); std::stack<std::string> s; s.push("a"); s.emplace(2, 'b'); CHECK(s.top() == "bb"); s.pop(); CHECK(s.top() == "a" && !s.empty()); std::stack<int, std::vector<int>> sv({1, 2, 3}); CHECK(sv.top() == 3); std::queue<int, std::list<int>> ql; ql.push(3); CHECK(ql.front() == 3);
    std::priority_queue<int> p; for (int i = 0; i < 1000; i++) p.push(rnd(10000)); int last = 10000; while (!p.empty()) { CHECK(p.top() <= last); last = p.top(); p.pop(); } std::priority_queue<std::pair<int, int>, std::vector<std::pair<int, int>>, std::greater<>> pg; pg.emplace(3, 1); pg.push({1, 2}); pg.push({2, 0}); CHECK(pg.top().first == 1); auto cmp = [](int a, int b) { return a % 10 < b % 10; }; std::priority_queue<int, std::vector<int>, decltype(cmp)> pc(cmp); pc.push(18); pc.push(21); CHECK(pc.top() == 18);
    return bad;
}
