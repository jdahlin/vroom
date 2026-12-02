/* cxx-run-flags: -std=c++20 */
/* [expr.const], [temp.inst]: a static constexpr data member of a class template whose initializer calls a private constexpr member function template of the class (a fold over its arguments), read by a member function's body while the class's bodies are analysed (llvm-libc cpp::is_integral). */
template <class A, class B> constexpr bool same_v = false;
template <class A> constexpr bool same_v<A, A> = true;
template <class T> struct is_int {
 private:
  template <typename Head, typename... Args>
  static constexpr bool any_of() { return (... || same_v<Head, Args>); }
 public:
  inline static constexpr bool value = any_of<T, char, int, long>();
  bool check() const { return value; }
};
static_assert(is_int<int>::value);
static_assert(!is_int<double>::value);
int main() { is_int<long> x; return x.check() ? 0 : 1; }
