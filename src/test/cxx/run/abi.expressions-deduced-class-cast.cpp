/* [abi:expressions]: a functional cast to a class template whose arguments
   are deduced, V(t) or ns::V{t}, mangles the template's name as its type
   (libc++'s views::iota returns decltype(ranges::iota_view(...))). */
template <class A> struct V {
    A a;
    V(A x) : a(x) {}
};
namespace n {
namespace o {
template <class A> struct U {
    A a;
    U(A x) : a(x) {}
};
} // namespace o
template <class T> auto i(T t) -> decltype(o::U(t))
{
    return o::U(t);
}
} // namespace n
template <class T> auto f(T t) -> decltype(V(t)) { return V(t); }
template <class T> auto g(T t) -> decltype(n::o::U(t)) { return n::o::U(t); }
template <class T> auto h(T t) -> decltype(n::o::U{t}) { return n::o::U{t}; }

int main()
{
    return f(1).a + g(2).a + h(3).a + n::i(4).a != 10;
}
