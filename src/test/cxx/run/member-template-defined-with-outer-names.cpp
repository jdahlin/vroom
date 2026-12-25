/* cxx-run-flags: -std=c++20 */
/* [basic.lookup.unqual], [temp.over.link]/6: the return type of a member template defined outside its class is looked up
   outside the class, and is the declared one when the types are the same */
struct Dense {
};
template <class M, unsigned Mode> struct View;
template <class M, unsigned Mode, class K> struct Impl;
template <class D> struct Matrix {
};
template <class M_, unsigned Mode_> struct Impl<M_, Mode_, Dense> {
    using Type = View<M_, Mode_>;
    enum { Mode = Mode_ };
    int seen = 0;
    template <class O> Type &assign(const Matrix<O> &);
    template <class O> Type &operator=(const Matrix<O> &);
    View<M_, Mode> &plain(int);
};
template <class M, unsigned Mode> struct View : Impl<M, Mode, Dense> {
    using Impl<M, Mode, Dense>::operator=;
};
template <class M, unsigned Mode>
template <class O>
View<M, Mode> &Impl<M, Mode, Dense>::assign(const Matrix<O> &)
{
    seen += 1;
    return *static_cast<Type *>(this);
}
template <class M, unsigned Mode>
template <class O>
View<M, Mode> &Impl<M, Mode, Dense>::operator=(const Matrix<O> &)
{
    seen += 10;
    return *static_cast<Type *>(this);
}
using U = char;
template <class M> struct Outer {
    using U = int;
    template <class O> char f(O);
};
template <class M> template <class O> U Outer<M>::f(O)
{
    return 'o';
}
int main()
{
    View<int, 2> v;
    v.assign(Matrix<char>());
    v = Matrix<long>();
    return v.seen != 11 || Outer<int>().f(1) != 'o';
}
