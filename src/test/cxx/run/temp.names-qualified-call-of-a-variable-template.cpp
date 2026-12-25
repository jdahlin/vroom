/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.names]/8: a qualified template-id of a variable template names an object, called through its operator()
extern "C" int printf(const char *, ...);
namespace style {
template <class R> struct Invoker { template <class T> R operator()(const T &t, int i) const { return R(t.v * i); } };
template <class R> inline constexpr Invoker<R> evaluate{};
struct Width { int v; };
}
struct Holder { template <class R> static constexpr style::Invoker<R> evaluate{}; };
template <class U> U twice(style::Width w) { return style::evaluate<U>(w, 2); }
int main() {
    style::Width w{3};
    printf("%d %d %d\n", style::evaluate<int>(w, 1), Holder::evaluate<int>(w, 3), twice<int>(w));
}
