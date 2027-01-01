#include <optional>
#include <variant>
#include <string>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
template <class... T> struct over : T... { using T::operator()...; };
template <class... T> over(T...) -> over<T...>;
struct NC { NC(NC &&) = default; NC(int) {} NC &operator=(NC &&) = default; };
struct Thr { Thr() {} Thr(const Thr &) { throw 1; } Thr &operator=(const Thr &) { return *this; } };
using V = std::variant<int, std::string, double>;
static_assert(std::is_trivially_copyable_v<std::optional<int>> && std::is_trivially_destructible_v<std::optional<int>> && !std::is_trivially_copyable_v<std::optional<std::string>>);
static_assert(!std::is_copy_constructible_v<std::optional<NC>> && std::is_move_constructible_v<std::optional<NC>> && !std::is_copy_assignable_v<std::optional<NC>>);
static_assert(std::is_trivially_copyable_v<std::variant<int, char>> && !std::is_copy_constructible_v<std::variant<NC, int>> && std::is_move_assignable_v<std::variant<NC, int>>);
constexpr std::variant<int, float, char> cv = 'c';
static_assert(cv.index() == 2 && std::get<char>(cv) == 'c' && std::visit([](auto x) { return int(x); }, cv) == 99);
constexpr std::optional<int> co = 3; static_assert(*co == 3 && co == 3 && co != std::nullopt && co < 4 && std::optional<int>() < co);
static_assert(sizeof(std::variant<int, char>) == 8 && sizeof(std::optional<char>) == 2);
int main() {
    std::optional<std::string> a, b = "hello"; CHECK(!a && b && *b == "hello" && b->size() == 5 && a.value_or("x") == "x"); a = b; CHECK(a == b); a = std::nullopt; CHECK(!a.has_value());
    std::swap(a, b); CHECK(a && !b); a = "x"; a = std::move(b); CHECK(!a); a.emplace(3, 'q'); CHECK(a == "qqq"); std::optional<const char *> cs = "abc"; a = cs; CHECK(*a == "abc");
    try { b.value(); CHECK(false); } catch (const std::bad_optional_access &) {}
    std::optional<std::vector<int>> ov(std::in_place, {1, 2, 3}); CHECK(ov->size() == 3); std::optional<bool> ob = std::optional<int>(); CHECK(!ob);
    V v; CHECK(v.index() == 0 && std::get<0>(v) == 0); v = "str"; CHECK(v.index() == 1); v = 2.5; CHECK(std::get<double>(v) == 2.5); V w = std::string(40, 'x'); v = w; CHECK(v == w && std::get<1>(v).size() == 40); w = 7; CHECK(w < v && w != v); std::swap(v, w); CHECK(std::holds_alternative<int>(v) && w.index() == 1);
    auto f = over{[](int) { return 1; }, [](const std::string &) { return 2; }, [](double) { return 3; }}; CHECK(std::visit(f, v) == 1 && std::visit(f, w) == 2);
    CHECK(std::visit([](auto &&x, auto &&y) { return int(sizeof x) * 100 + int(sizeof y); }, v, w) == int(sizeof(int) * 100 + sizeof(std::string))); int seen = 0; std::visit([&](auto &) { seen++; return 5; }, v); CHECK(seen == 1);
    try { std::get<2>(v); CHECK(false); } catch (const std::bad_variant_access &) {} CHECK(std::get_if<int>(&v) && !std::get_if<1>(&v));
    std::variant<int, Thr> t; try { t.emplace<1>(Thr()); CHECK(false); } catch (int) {} CHECK(t.valueless_by_exception() && t.index() == std::variant_npos);
    std::variant<std::string, bool> sb = "text"; CHECK(sb.index() == 0); std::variant<std::monostate, NC> m; CHECK(m.index() == 0); CHECK(std::hash<V>()(v) != std::hash<V>()(w));
    std::vector<V> vs; for (int i = 0; i < 50; i++) { vs.push_back(i); vs.push_back(std::to_string(i)); } CHECK(std::get<1>(vs[99]) == "49");
#if __cplusplus >= 202002L
    CHECK((v <=> w) < 0); CHECK(std::visit<long>(f, v) == 1);
#endif
#if __cplusplus > 202002L
    CHECK(co.transform([](int i) { return i * 2; }) == 6 && co.and_then([](int) { return std::optional<char>(); }) == std::nullopt);
#endif
    return bad;
}
