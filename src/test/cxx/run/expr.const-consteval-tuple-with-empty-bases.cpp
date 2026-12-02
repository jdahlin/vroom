/* cxx-run-flags: -std=c++20 */
/* [expr.const], [intro.object]/9: a consteval function returning a tuple-like class whose leaf derives privately from an empty element class (libc++'s tuple<E>): converting the object to its empty bases while evaluating (V8 regexp-bytecodes-inl.h GetOperandsTuple). */
struct E { constexpr int tag() const { return 7; } };
template <int I, class T> struct Leaf : private T {
  constexpr Leaf() : T() {}
  constexpr const T &get() const { return *this; }
};
template <class... Ts> struct Impl;
template <class T> struct Impl<T> : Leaf<0, T> {
  constexpr Impl() : Leaf<0, T>() {}
};
template <class T> struct Tuple : Impl<T> {
  constexpr Tuple() : Impl<T>() {}
};
consteval auto f() { return Tuple<E>{}; }
constexpr auto c = f();
static_assert(c.get().tag() == 7);
int main() { return 0; }
