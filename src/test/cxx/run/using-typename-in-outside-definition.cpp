/* cxx-run-flags: -std=c++20 */
/* [namespace.udecl]/20, [temp.over.link]/5: the type a using-declaration with typename introduces is the same named inside
   the class and as typename C<T>::I in a member's definition */
template <class T> struct Base {
    using I = T;
};
template <class T> struct Class : Base<T> {
    using typename Base<T>::I;
    I made(int);
    static I same(I, const I &);
    static int count(I *);
};
template <class T> typename Class<T>::I Class<T>::made(int n)
{
    return n;
}
template <class T> typename Class<T>::I Class<T>::same(typename Class<T>::I a, const typename Class<T>::I &b)
{
    return a + b;
}
template <class T> int Class<T>::count(typename Class<T>::I *p)
{
    return *p;
}
int main()
{
    Class<int> c;
    int n = 3;
    return c.made(2) != 2 || c.same(1, 2) != 3 || c.count(&n) != 3;
}
