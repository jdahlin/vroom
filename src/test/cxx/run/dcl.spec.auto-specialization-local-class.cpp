/* [dcl.spec.auto]/13: a specialization returning a class of its own */
template <class T> constexpr auto create(); struct tag{};  template <> constexpr inline auto create<tag>() { struct L{int a,b;}l{2,3}; return l; } static constexpr auto d = create<tag>(); int main() { return d.a-2;}
