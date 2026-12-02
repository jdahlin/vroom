/* [class.mem]/6, [except.spec]: a constructor's noexcept-specifier naming
   static constexpr members declared after it, in a class template: analysed
   with the class complete, the members defined on demand; the traits see
   the values (abseil's FixedArray(const FixedArray&)
   noexcept(NoexceptCopyable())) */
template <class T> struct A {
  T v{};
  A() {}
  A(const A &o) noexcept(Copyable()) : v(o.v) {}
  A(A &&o) noexcept(Movable()) : v(o.v) {}
  static constexpr bool Copyable() { return false; }
  static constexpr bool Movable() { return sizeof(T) > 0; }
};
static_assert(__is_nothrow_constructible(A<int>, A<int> &&));
static_assert(!__is_nothrow_constructible(A<int>, const A<int> &));
int main() { A<int> a; A<int> b(static_cast<A<int> &&>(a)); return b.v; }
