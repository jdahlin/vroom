// [temp.dep.candidate]/1: a function declared after the template is a
// candidate only of a call with a type-dependent argument: what a cast, an
// operator or a call makes of one, this, a placeholder's initializer
namespace N {
struct S {
    int v;
};
inline int f(const void *) { return 1; }
template <class T> T *same(T *p) { return p; }
template <class T> struct holder {
    int own() { return f(this); }
};
template <class T> int by_address(T &r) { return f(&r); }
template <class T> int by_call(T *p) { return f(same(p)); }
template <class T> int by_alias(T *p)
{
    using pointer = T *;
    pointer q = p;
    return f(q);
}
template <class T> int by_placeholder(T *p)
{
    int n = 0, *unrelated = &n;
    auto q = p, r = (q);
    return f(r) + f(unrelated) - 1;
}
struct late {};
inline int f(late *) { return 5; }
inline int f(holder<int> *) { return 7; }
}

int main()
{
    N::late l;
    N::holder<int> h;
    return N::by_address(l) + N::by_call(&l) + N::by_alias(&l) + N::by_placeholder(&l) + h.own() - 27;
}
