/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2, [conv.ptr]: a pointer to a class converts to a pointer
// to a base, never to a pointer to an array, so first_scalar(T (*)[N]) is no
// candidate for first_scalar(Class *) (boost smart_ptr allocate_shared_array).
typedef decltype(sizeof 0) size_t;
template<class T> struct ms { typedef T type; };
template<class T, size_t N> struct ms<T[N]> { typedef typename ms<T>::type type; };
template<class T> constexpr inline T *fs(T *p) noexcept { return p; }
template<class T, size_t N> constexpr inline typename ms<T>::type *fs(T (*p)[N]) noexcept { return fs(&(*p)[0]); }
struct C { int v; };
template<class A> struct B {
    typedef typename A::value_type type;
    template<class U> B(const U &, type *start) { first = fs(start); }
    typename A::value_type *first;
};
struct A { typedef C value_type; };
int main()
{
    C c[2];
    B<A> b(0, c);
    return b.first == &c[0] ? 0 : 1;
}
