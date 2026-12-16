/* [class.copy.ctor]/6: a copy constructor whose constraints are not satisfied is user-declared: none is implicit */
/* cxx-run-flags: -std=c++20 */
template <bool B> struct X {
    X() = default;
    X(const X &) requires B = default;
};
template <class T> concept Copies = requires(const T &t) { T(t); };
static_assert(Copies<X<true>> && !Copies<X<false>>);
static_assert(!__is_constructible(X<false>, X<false> &));
int main() { return 0; }
