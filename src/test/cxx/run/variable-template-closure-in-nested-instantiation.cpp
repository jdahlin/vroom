// A variable template's closure type keeps its own variable as the context
// when another variable's initializer is what instantiates it.
template <class F, class... A> inline constexpr bool inv = true;
template <class F> constexpr const bool *req(F) { return &inv<F, int>; }
template <class T> inline constexpr const bool *inner = req([](auto v) -> decltype(v.x) {});
struct S { int x; };
template <class T> inline constexpr auto outer = inner<T>;
const bool *b = outer<S>;
int main() { return b ? 0 : 1; }
