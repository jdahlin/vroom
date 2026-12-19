/* cxx-run-flags: -std=c++20 */
/* [temp.class.order]: conv<Y[], T[]> is more specialized than conv<Y, T[]> and conv<Y[N], T[]> than that */
typedef decltype(sizeof 0) size_t;
template <class Y, class T> struct conv { static constexpr int value = 1; };
template <class Y, class T> struct conv<Y, T[]> { static constexpr int value = 2; };
template <class Y, class T> struct conv<Y[], T[]> { static constexpr int value = 3; };
template <class Y, size_t N, class T> struct conv<Y[N], T[]> { static constexpr int value = 4; };
static_assert(conv<int, int>::value == 1);
static_assert(conv<int *, int[]>::value == 2);
static_assert(conv<int[], int[]>::value == 3);
static_assert(conv<int[5], int[]>::value == 4);
int main() { return 0; }
