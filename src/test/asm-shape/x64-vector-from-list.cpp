/* A vector class made from a list of constants is one constant of the pool.
 *
 * Why: the constructor copies the list, whose address and length travel in a
 * std::initializer_list, into lanes it cleared first.  The address stayed in a slot, so the
 * list, the cleared lanes and the copy were all made in memory, then read back in two halves:
 * loads that wait for the stores before them (SkMatrixPriv::MapRect, 5 times clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: _Z4flipPf: rsp
 * NO-MATCH: _Z4flipPf: movq
 * MATCH: _Z4flipPf: mulps
 * NO-MATCH: _Z5mixedPff: \(%rsp\), %r
 */
namespace std
{
template <class T> class initializer_list
{
    const T *first;
    unsigned long count;

  public:
    constexpr const T *begin() const { return first; }
    constexpr unsigned long size() const { return count; }
};
} // namespace std
typedef float __attribute__((vector_size(16))) Lanes;
template <int N, class T> struct Vec {
    Vec<N / 2, T> lo, hi;
    Vec() : lo(), hi() {}
    Vec(std::initializer_list<T> list)
    {
        T lanes[N] = {0};
        unsigned long n = list.size() < N ? list.size() : N;
        __builtin_memcpy(lanes, list.begin(), n * sizeof(T));
        __builtin_memcpy(&lo, lanes, sizeof lo);
        __builtin_memcpy(&hi, lanes + N / 2, sizeof hi);
    }
};
template <class T> struct Vec<1, T> {
    T val;
    Vec() : val() {}
};
static inline Lanes lanes_of(const Vec<4, float> &v)
{
    Lanes l;
    __builtin_memcpy(&l, &v, 16);
    return l;
}
void flip(float *p)
{
    Vec<4, float> signs{1.f, 1.f, -1.f, -1.f};
    Lanes l;
    __builtin_memcpy(&l, p, 16);
    l *= lanes_of(signs);
    __builtin_memcpy(p, &l, 16);
}
void mixed(float *p, float x)
{
    Vec<4, float> scale{x, 1.f, x, 1.f};
    Lanes l;
    __builtin_memcpy(&l, p, 16);
    l *= lanes_of(scale);
    __builtin_memcpy(p, &l, 16);
}
