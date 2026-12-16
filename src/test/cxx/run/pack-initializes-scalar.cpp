/* [temp.variadic]/5, [dcl.init]/17: in a specialization a parenthesized initializer that is a pack expansion of one
   element initializes a scalar or a reference from it (libstdc++'s deque::_M_emplace_aux) */
template <class T> struct D {
    template <class... Args> int aux(int pos, Args &&...args);
    template <class... Args> int refer(Args &&...args);
};
template <class T> template <class... Args> int D<T>::aux(int pos, Args &&...args)
{
    T x_copy(static_cast<Args &&>(args)...);
    return pos + x_copy;
}
template <class T> template <class... Args> int D<T>::refer(Args &&...args)
{
    T &r(static_cast<Args &&>(args)...);
    r += 1;
    return r;
}
int main()
{
    D<int> d;
    int v = 4;
    return d.aux(1, 2) == 3 && d.refer(v) == 5 && v == 5 ? 0 : 1;
}
