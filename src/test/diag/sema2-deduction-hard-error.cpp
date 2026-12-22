/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.deduct]/8: an error in the instantiation of a class is not in the
   immediate context of the deduction */
template <class T> struct Bits { static_assert(sizeof(T) == 8, "Unsupported type"); static constexpr int len = 52; };
template <bool B, class T = void> struct ei {};
template <class T> struct ei<true, T> { using type = T; };
template <class T> struct Pair { T hi, lo; };
template <class T, class = typename ei<(Bits<T>::len < 128)>::type> int f(T);
int f(...);
int main() { return f(Pair<double>{}); }
