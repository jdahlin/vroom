/* cxx-run-flags: -std=c++20 */
/* [over.match.copy]: Vec<const T> from Vec<T> by the conversion function
   template operator Vec<const U>(), the class having constructor templates
   that take a span or an array (not another Vec): the conversion function is
   the candidate (V8's base::Vector; return v and VectorOf(p, n)). */
template <class T, unsigned long N> struct Span {
    T *p;
};
template <class A, class B> inline constexpr bool convertible_v = false;
template <class A> inline constexpr bool convertible_v<A, A> = true;
template <class T> inline constexpr bool convertible_v<T *, const T *> = true;

template <typename T> class Vec final {
  public:
    constexpr Vec() = default;
    constexpr Vec(T *d, unsigned long n) : d_(d), n_(n) {}
    template <typename U, unsigned long n>
        requires convertible_v<U *, T *>
    constexpr Vec(Span<U, n> s) : d_(s.p), n_(n) {}
    template <typename U>
        requires convertible_v<T *, const U *> && (sizeof(U) == sizeof(T))
    constexpr operator Vec<const U>() const
    {
        return {d_, n_};
    }
    T *d_ = nullptr;
    unsigned long n_ = 0;
};

Vec<const int> widen(Vec<int> v)
{
    return v;
}

template <typename T> Vec<T> VectorOf(T *p, unsigned long n)
{
    return {p, n};
}
Vec<const int> of(int *p, unsigned long n)
{
    return VectorOf(p, n);
}

int main()
{
    int x[3] = {1, 2, 3};
    Vec<const int> a = widen(Vec<int>(x, 3));
    Vec<const int> b = of(x, 2);
    return a.n_ == 3 && b.n_ == 2 && a.d_[1] == 2 ? 0 : 1;
}
