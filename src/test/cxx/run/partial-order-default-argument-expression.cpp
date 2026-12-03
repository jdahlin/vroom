/* [temp.deduct.partial], [temp.deduct.type]/5.3: an argument that is an
   expression naming the template's parameters (a default argument
   C::is_const) is a non-deduced context in partial ordering (libc++'s
   swap(__bit_reference<_Cp>, __bit_reference<_Cp>) against swap(_Tp &,
   _Tp &) and swap(__bit_reference<_Cp>, __bit_reference<_Dp>)) */
namespace s {
template <class T> int swap(T &, T &) { return 1; }
template <class C, bool = C::is_const> struct ref {
    int *p;
};
template <class C> int swap(ref<C>, ref<C>) { return 2; }
template <class C, class D> int swap(ref<C>, ref<D>) { return 3; }
struct vec {
    static constexpr bool is_const = false;
};
struct cvec {
    static constexpr bool is_const = true;
};
} // namespace s
int main()
{
    int x = 0;
    s::ref<s::vec> a{&x}, b{&x};
    s::ref<s::cvec> c{&x};
    int i = 0, j = 0;
    return swap(a, b) == 2 && swap(a, c) == 3 && s::swap(i, j) == 1 ? 0 : 1;
}
