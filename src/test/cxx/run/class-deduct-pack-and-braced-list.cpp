/* [over.match.class.deduct], [temp.variadic]/5: a braced list mixing a
   braced-init-list element, which deduces nothing, and a pack expansion */
struct S {
    int x, y;
};
template <class T> struct V {
    int n;
    V(S s, T a, T b) : n(s.x * 100 + s.y * 10 + a - b) {}
};
template <class... A> int g(A... a)
{
    V v{{1, 2}, a...};
    return v.n;
}
template <class T> struct W {
    int n;
    W(T a, T b, S s) : n(a * 100 + b * 10 + s.y) {}
};
template <class... A> int h(A... a)
{
    W w{a..., {3, 4}};
    return w.n;
}
int main()
{
    if (g(5, 3) != 122)
        return 1;
    if (h(1, 2) != 124)
        return 2;
    return 0;
}
