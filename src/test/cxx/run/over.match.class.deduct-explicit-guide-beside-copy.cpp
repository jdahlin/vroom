/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.class.deduct]: an explicit guide from another specialization is no
// candidate of a copy-initialization, which copies
extern "C" int printf(const char *, ...);
template <class T, int N = 0> struct Vec {
    T t;
    static constexpr int size = N;
    Vec(T v) : t(v) {}
    template <int M> explicit Vec(const Vec<T, M> &o) : t(o.t) {}
    Vec(const Vec &) = default;
};
template <class T, int M> explicit Vec(const Vec<T, M> &) -> Vec<T, 0>;
int main() { Vec<int, 32> a(3); Vec<int> e(4); Vec c = e; Vec d(a); printf("%d %d %d\n", c.t, d.t, d.size); }
