template <class F, class... A> inline constexpr bool inv = true;
template <class F> constexpr const bool *req(F) { return &inv<F, int>; }
template <class T> inline constexpr const bool *vt = req([](auto v) -> decltype(v.x) {});
struct S { int x; };
const bool *b = vt<S>;
int main() { return b ? 0 : 1; }
