// the substitution test of a library's converting constructor (-isystem)
#ifndef NARROWING_OVERLOAD_H
#define NARROWING_OVERLOAD_H
template <typename T> T &&declval();
template <typename T> struct Identity {
    using type = T;
};
template <typename T> auto narrowing_test(T (&&)[1]) -> Identity<T>;
template <typename D, typename S>
using NarrowingCheck = decltype(narrowing_test<D>({declval<S>()}));
template <typename T> struct Overload {
    template <typename U> auto operator()(T, U &&) const -> NarrowingCheck<T, U>;
};
template <typename A>
auto selected(int) -> decltype(declval<Overload<int>>()(declval<A>(), declval<A>()), 1);
template <typename A> auto selected(long) -> char;

#endif
