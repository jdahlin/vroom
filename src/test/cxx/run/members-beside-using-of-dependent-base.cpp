/* cxx-run-flags: -std=c++20 */
/* [temp.dep.type]/6, [namespace.udecl]/14: begin and end that a dependent base's using-declaration brings, and a member
   function beside such a using-declaration of its name */
template <class T> struct List {
    int values[3] = {1, 2, 3};
    typedef const int &const_reference;
    const int *begin() const { return values; }
    const int *end() const { return values + 3; }
};
template <class T, class B = List<T>> struct Payload : B {
    using B::begin;
    using B::end;
    int sum(const Payload &o)
    {
        int n = 0;
        for (typename B::const_reference v : o)
            n += v;
        return n;
    }
};
template <class D> struct Base {
    int seen = 0;
    D &scale(int v)
    {
        seen += v;
        return *static_cast<D *>(this);
    }
    D &scale() { return scale(100); }
};
template <class D, class K> struct Heir : Base<D> {
    typedef Base<D> Super;
    using Super::scale;
    typedef typename K::X S;
    D &scale(int a, const S &v);
    D &scale(long n, char c, int);
    template <class T> D &scale(T *);
};
template <class D, class K> D &Heir<D, K>::scale(int a, const S &v)
{
    return scale(a + v);
}
template <class D, class K> D &Heir<D, K>::scale(long, char, int)
{
    return scale();
}
template <class D, class K> template <class T> D &Heir<D, K>::scale(T *)
{
    return scale(1000);
}
struct Types {
    typedef int X;
};
struct Final : Heir<Final, Types> {
};
int main()
{
    Payload<int> p;
    Final f;
    f.scale(1, 2).scale(1L, 'c', 1).scale(&f);
    return p.sum(p) != 6 || f.seen != 1103;
}
