/* [dcl.spec.auto]/11: a member function with a placeholder return type may
   be declared in its class and defined outside it, a class template's too
   (V8's CallInterfaceDescriptor::DefaultRegisterArray). */
struct D {
    static constexpr inline auto Registers();
    static constexpr inline auto Count();
    auto value() const;
    decltype(auto) ref();
    int n = 5;
    int use();
};
constexpr auto D::Registers() { return 3; }
constexpr auto D::Count() { return Registers() + 1; }
auto D::value() const { return n * 2L; }
decltype(auto) D::ref() { return (n); }
template <class T> struct W {
    static auto twice(T v);
    auto get();
    T t = 3;
};
template <class T> auto W<T>::twice(T v) { return v * 2; }
template <class T> auto W<T>::get() { return twice(t); }
int D::use() { return value() + ref(); }
static_assert(D::Count() == 4);
static_assert(sizeof(D().value()) == sizeof(long));
struct E : D { auto more(); };
auto E::more() { return Registers(); }
int main()
{
    D d;
    d.ref() = 6;
    W<int> w;
    E e;
    return !(d.n == 6 && d.use() == 18 && w.get() == 6 && e.more() == 3 && d.value() == 12);
}
