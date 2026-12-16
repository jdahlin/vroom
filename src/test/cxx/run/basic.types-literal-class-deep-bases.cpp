// [basic.types]/10: whether a class with a chain of 64 bases is a literal type
// is judged once for each base (std::tuple's, not 2^64 times).
/* cxx-run-flags: -std=c++20 */
template <int N> struct Chain : Chain<N - 1> {
    int value = N;
    constexpr Chain() {}
};
template <> struct Chain<0> {
};
constexpr Chain<64> chain;
constexpr int last(Chain<64> c) { return c.value; }
static_assert(last(chain) == 64);
int main() { return chain.Chain<1>::value - 1; }
