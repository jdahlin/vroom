/* [abi:mangle.unresolved-name] [impl.clang]: a variable template-id whose
   qualifier the class's instantiation has made known is mangled with all the
   names of that class, however it was written. */
template <bool B> struct Enable {
    using type = int;
};
namespace n
{
template <class A> struct P {
    template <class T> static constexpr bool v = sizeof(T) == 1;
    struct Inner {
        template <class T> static constexpr bool v = sizeof(T) == 1;
    };
};
template <class A> struct Alias {
    using type = P<A>;
};
} // namespace n
template <class A> struct O {
    using Q = n::P<A>;
    template <class T> Enable<n::P<int>::template v<T>> a(T *) { return {}; }
    template <class T> Enable<n::P<A>::template v<T>> b(T *) { return {}; }
    template <class T> Enable<n::P<A>::Inner::template v<T>> c(T *)
    {
        return {};
    }
    template <class T> Enable<n::Alias<A>::type::template v<T>> d(T *)
    {
        return {};
    }
    template <class T> Enable<::n::P<A>::template v<T>> e(T *) { return {}; }
    template <class T> Enable<Q::template v<T>> f(T *) { return {}; }
};
void u()
{
    O<int> o;
    char *p = nullptr;
    o.a(p);
    o.b(p);
    o.c(p);
    o.d(p);
    o.e(p);
    o.f(p);
}
// MANGLE: _ZN1OIiE1aIcEE6EnableIXsr1n1PIiEE1vIT_EEEPS3_
// MANGLE: _ZN1OIiE1bIcEE6EnableIXsr1n1PIiEE1vIT_EEEPS3_
// MANGLE: _ZN1OIiE1cIcEE6EnableIXsr1n1PIiE5InnerE1vIT_EEEPS3_
// MANGLE: _ZN1OIiE1dIcEE6EnableIXsr1n1PIiEE1vIT_EEEPS3_
// MANGLE: _ZN1OIiE1eIcEE6EnableIXsr1n1PIiEE1vIT_EEEPS3_
// MANGLE: _ZN1OIiE1fIcEE6EnableIXsr1n1PIiEE1vIT_EEEPS3_
