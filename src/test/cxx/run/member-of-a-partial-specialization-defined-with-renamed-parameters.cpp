/* cxx-run-flags: -std=c++20 */
// [temp.mem]/1, [basic.lookup.qual]/3: the definition names the partial
// specialization's parameter E as A (boost leaf handler_argument_traits_defaults).
template<class E, bool B = false> struct S;
template<class E> struct S<E, false> {
    using error_type = E;
    template<class T> const error_type *check(T const &) noexcept;
    template<class T> error_type *check(T &) noexcept;
};
template<class A> template<class Tup>
typename S<A, false>::error_type const *S<A, false>::check(Tup const &t) noexcept { return 0; }
template<class A> template<class Tup>
typename S<A, false>::error_type *S<A, false>::check(Tup &t) noexcept { return &t; }
int main() { S<int, false> s; int x = 3; const int y = 4; return (s.check(x) != &x) + (s.check(y) != 0); }
