namespace s {
template <class T> struct size;
template <class T> constexpr int size_v = size<T>::value;
template <int N> struct seq {};
template <class F, class T, int N> constexpr int impl(F &&, T &&, seq<N>) { return N; }
template <class F, class T>
constexpr int apply(F &&f, T &&t) noexcept(noexcept(impl(f, t, seq<size_v<T>>())))
{ return impl(f, t, seq<size_v<T>>()); }
struct tag {};
}
template <class O, class M> int apply(O *o, const M &m) { return *o + 1; }
int main() { int x = 1; int *p = &x; const s::tag t{}; return apply(p, t) == 2 ? 0 : 1; }
