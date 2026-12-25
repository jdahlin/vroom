/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_vector_size]: a size is judged as the number it is, not by its low
   word, written or substituted, and one too large is no substitution */
constexpr __int128 wide = ((__int128)1 << 64) + 4;
typedef int Written __attribute__((ext_vector_type(wide)));
typedef int Negative __attribute__((ext_vector_type(-4)));
template <__int128 N> struct Lanes {
    typedef int V __attribute__((ext_vector_type(N)));
};
Lanes<wide>::V too_large;
Lanes<-4>::V negative;
Lanes<4>::V right;
template <__int128 N>
auto lanes(int)
    -> decltype((int __attribute__((ext_vector_type(N))) *)0, char());
template <__int128> int lanes(...);
static_assert(sizeof(lanes<4>(0)) == 1);
static_assert(sizeof(lanes<wide>(0)) == 4);
static_assert(sizeof(lanes<-4>(0)) == 4);
