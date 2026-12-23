/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.spec.partial.order], [temp.deduct.type]/8: partial specializations
// whose arguments are arrays of a parameter's bound, ordered by deducing one's
// bound from the other's parameter (the standard library's extent_v)
using size = decltype(sizeof 0);
template <class T, unsigned I = 0> inline constexpr size extent = 0;
template <class T, size S> inline constexpr size extent<T[S], 0> = S;
template <class T, unsigned I, size S>
inline constexpr size extent<T[S], I> = extent<T, I - 1>;
template <class T> inline constexpr size extent<T[], 0> = 0;
template <class T, unsigned I>
inline constexpr size extent<T[], I> = extent<T, I - 1>;

template <class T, class U> struct Pick { static constexpr int kind = 0; };
template <class T, class U, size S> struct Pick<T[S], U> {
  static constexpr int kind = 1;
};
template <class T, size S> struct Pick<T[S], int> {
  static constexpr int kind = 2;
};

int main() {
  if (extent<const char32_t[1]> != 1 || extent<int[2][3], 1> != 3 ||
      extent<int[][4], 1> != 4 || extent<int[]> != 0 || extent<int> != 0)
    return 1;
  return Pick<int[2], int>::kind == 2 && Pick<const int[2], char>::kind == 1 &&
                 Pick<int, int>::kind == 0
             ? 0
             : 2;
}
