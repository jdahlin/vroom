// A closure type in the default argument of a function that is neither
// inline nor a specialization is unique to the unit, $_N, when it is
// another template's argument (clang: _Z3invI3$_0JiEE).
template <class F, class... A> inline constexpr bool inv = true;
template <class F> const bool *use(F) { return &inv<F, int>; }

const bool *d(const bool *p = use([](int) {})) { return p; }

namespace n {
const bool *e(const bool *p = use([](int) {})) { return p; }
} // namespace n

int main() { return d() && n::e() ? 0 : 1; }
