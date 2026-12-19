/* [temp.deduct.type]/5.1, [temp.class.order]: two partial specializations
   whose enable_if_t conditions are non-deduced contexts are ordered by their
   other arguments, void(P0, P1) before void(P0, P1, PN...) (boost asio's
   prefer_fn::call_traits). */
template <bool, class T = void> struct enable_if { typedef T type; };
template <class T> struct enable_if<false, T> {};
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
enum overload_type { one, two, many, ill_formed };
template <class Impl, class T, class Properties, class = void, class = void>
struct call_traits {
    static constexpr overload_type overload = ill_formed;
    typedef void result_type;
};
template <class Impl, class T, class P>
struct call_traits<Impl, T, void(P), void, void> {
    static constexpr overload_type overload = one;
    typedef T result_type;
};
template <class Impl, class T, class P0, class P1>
struct call_traits<Impl, T, void(P0, P1),
    enable_if_t<call_traits<Impl, T, void(P0)>::overload != ill_formed>,
    enable_if_t<call_traits<Impl, typename call_traits<Impl, T, void(P0)>::result_type, void(P1)>::overload != ill_formed>> {
    static constexpr overload_type overload = two;
    typedef T result_type;
};
template <class Impl, class T, class P0, class P1, class... PN>
struct call_traits<Impl, T, void(P0, P1, PN...),
    enable_if_t<call_traits<Impl, T, void(P0)>::overload != ill_formed>,
    enable_if_t<call_traits<Impl, typename call_traits<Impl, T, void(P0)>::result_type, void(P1, PN...)>::overload != ill_formed>> {
    static constexpr overload_type overload = many;
    typedef T result_type;
};
struct fn {
    template <class T, class P0, class P1>
    enable_if_t<call_traits<fn, T, void(P0, P1)>::overload == two,
                typename call_traits<fn, T, void(P0, P1)>::result_type>
    operator()(T t, P0, P1) const { return t; }
};
int main()
{
    if (call_traits<fn, int, void(int, int)>::overload != two)
        return 1;
    if (call_traits<fn, int, void(int, int, int)>::overload != many)
        return 2;
    return fn()(5, 1, 2) == 5 ? 0 : 3;
}
