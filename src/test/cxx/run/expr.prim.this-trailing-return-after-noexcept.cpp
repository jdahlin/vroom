/* [expr.prim.this]/1: *this in a member template's trailing return type once a nested instantiation in its noexcept-specifier is done (QStringTokenizer's tokenize) */
template <class T> T &&dv(); template <class T> constexpr T &&fw(T &t) { return static_cast<T &&>(t); }
namespace Q { struct V { int n; template <class N, class... F> constexpr inline auto tok(N &&n, F... f) const noexcept(noexcept(qT(dv<const V &>(), fw<N>(n), f...))) -> decltype(qT(*this, fw<N>(n), f...)) { return qT(*this, fw<N>(n), f...); } };
template <class H, class N, class... F> constexpr auto qT(H &&h, N &&n, F... f) noexcept(sizeof(H) > 0) -> decltype(h.n + n) { return h.n + n + sizeof...(f); } }
int main() { Q::V v{3}; return v.tok(4) + v.tok(1, 2) - 12; }
