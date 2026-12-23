/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.argdep]/4, [temp.deduct]/8: a reserved name declared as a
// hidden friend, no friend for these argument types: an invalid call, not a
// builtin
struct count {
};
template <class T> struct esft {
    friend const esft *__esft_base(const count &, const esft *p) { return p; }
};
template <class T> T &&value();
template <class Y>
using base_t = decltype(__esft_base(value<const count &>(), value<Y *>()));
template <class Y, class = base_t<Y>> constexpr int has(int) { return 1; }
template <class Y> constexpr int has(long) { return 2; }
struct derived : esft<int> {
};
static_assert(has<derived>(0) == 1);
static_assert(has<int>(0) == 2);

int main() { return has<derived>(0) + has<int>(0) == 3 ? 0 : 1; }
