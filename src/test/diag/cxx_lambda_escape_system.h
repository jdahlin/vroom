// stands in for libstdc++: a system header that forwards its callable and
// returns it from an inner function, as std::ranges::any_of does
#pragma GCC system_header
template <class F> constexpr F forwarded(F f) { return f; }
template <class F> constexpr bool any_of_like(F f) { return forwarded(f)(); }
