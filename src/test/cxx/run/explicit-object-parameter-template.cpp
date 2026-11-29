/* [dcl.fct]/6 (C++23): an explicit object parameter in a member of a class
   template, and in a member template, declared, and not instantiated
   (libc++'s <__functional/bind_front.h> and std::basic_format_arg::visit):
   the parser reads it; instantiating one is refused until its meaning is
   analysed */
/* cxx-run-flags: -std=c++23 */
template <class T> struct Bound {
    T v;
    template <class S, class... A>
    constexpr auto operator()(this S &&self, A &&...) noexcept(true)
        -> decltype(self.v)
    {
        return self.v;
    }
};
template <class C> struct Arg {
    int type = 3;
    template <class V> decltype(auto) visit(this Arg arg, V &&)
    {
        return arg.type;
    }
};
int main()
{
    return 0;
}
