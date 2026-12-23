/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.order], [temp.alias]: a partial specialization more
// constrained than a primary template whose constraint's arguments pass
// through an alias template, which requires them to be valid in both
template <class T> struct Same { using type = T; };
template <class T> struct Held {};
template <class T> using Wrapped = Held<T>;
template <class T> concept Destructible = __is_destructible(T);

template <class I>
  requires Destructible<Wrapped<typename Same<I>::type>>
struct Guard { static constexpr int kind = 1; };
template <class I>
  requires Destructible<Wrapped<typename Same<I>::type>> && (sizeof(I) == 1)
struct Guard<I> { static constexpr int kind = 2; };

int main() {
  return Guard<int>::kind == 1 && Guard<char>::kind == 2 ? 0 : 1;
}
