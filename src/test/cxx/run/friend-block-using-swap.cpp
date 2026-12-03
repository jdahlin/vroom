/* [namespace.udecl]/8: a using-declaration in the body of a friend defined
   in a class is a block-scope one (LLVM's CachedHashString:
   friend void swap(...) { using std::swap; swap(...); }) */
namespace s {
template <class T> void sw(T &a, T &b) { T t = a; a = b; b = t; }
template <class T, unsigned N> void sw(T (&a)[N], T (&b)[N]) {}
}
struct C {
    int n;
    friend void swap(C &a, C &b)
    {
        using s::sw;
        sw(a.n, b.n);
    }
};
int main()
{
    C a{1}, b{2};
    swap(a, b);
    if (a.n != 2 || b.n != 1)
        return 1;
    return 0;
}
