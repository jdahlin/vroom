/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2: no conversion turns int * into a pointer to an array, so
// first_scalar(T (*)[N]) is no candidate for first_scalar(&(*p)[0]) (boost core).
typedef decltype(sizeof 0) size_t;
template<class T> struct ms { typedef T type; };
template<class T, size_t N> struct ms<T[N]> { typedef typename ms<T>::type type; };
template<class T> constexpr inline T *fs(T *p) noexcept { return p; }
template<class T, size_t N> constexpr inline typename ms<T>::type *fs(T (*p)[N]) noexcept { return fs(&(*p)[0]); }
int main() {
    int a[2][3];
    int *p = fs(a);
    int (*q)[3] = a;
    int *r = fs(q);
    return (p == &a[0][0] && r == p) ? 0 : 1;
}
