/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* The symbols of templates whose signatures name ([impl.clang]) the class
   template they are members of in a constraint (Tg<T> and its candidate
   after it, In as a member of the template's name), pointers to members as
   arguments, and template template-parameters unlike their arguments (Tt).
   A class template's own name in its nested name again (N ... S_ I ... E). */
struct Base {
    long p = 0;
};
template <class T> struct Tg : Base {
    template <class U>
    requires(!__is_same(U, Tg<T>))
    Tg &operator=(U)
    {
        p = 6;
        return *this;
    }
    struct In {};
    template <class U>
    int g(U)
    requires(!__is_same(U, In))
    {
        return 1;
    }
    template <class U>
    int h(U)
    requires(sizeof(U) == sizeof(Tg *) || !__is_same(U, const Tg))
    {
        return 2;
    }
};
struct M {};
template <class T> struct Wrap : Tg<T> {};
template <class T, int N, class... A> struct V {
    template <class U>
    int g(U)
    requires(!__is_same(U, V))
    {
        return 3;
    }
};
template <class T> struct V<T *, 3> {
    template <class U>
    int g(U)
    requires(!__is_same(U, V))
    {
        return 4;
    }
};

struct Y {
    int y;
    int f() const { return y; }
};
template <int Y::*P> int data(const Y &y) { return y.*P; }
template <const int Y::*P> int qualified(const Y &y) { return y.*P; }
template <int (Y::*P)() const> int member(const Y &y)
{
    if (P == nullptr)
        return -1;
    return (y.*P)();
}

template <class T> struct one {};
template <class...> struct many {};
template <class T, int N> struct arr {};
template <template <class...> class T> int f() { return 1; }
template <template <class...> class... T> int g() { return sizeof...(T); }
template <template <class T, int> class A> int h() { return 1; }
template <template <class T> class T> int k() { return 1; }
template <template <template <class> class> class T> int m() { return 1; }
template <template <class> class> struct tt {};
template <int... N> int ints() { return sizeof...(N); }
template <class T, T... N> int ts() { return sizeof...(N); }

namespace ns
{
template <class T> struct box {};
struct A {};
template <class T> int probe(const T &) { return 5; }
}

int main()
{
    Tg<M> t;
    Wrap<M> w;
    t = w;
    if (t.p != 6 || t.g(1) != 1 || t.h(1) != 2)
        return 1;
    V<int, 3, int, char> v;
    V<int *, 3> q;
    if (v.g(2) != 3 || q.g(2) != 4)
        return 2;
    Y y{7};
    if (data<&Y::y>(y) != 7 || qualified<&Y::y>(y) != 7 ||
        member<&Y::f>(y) != 7 || member<nullptr>(y) != -1)
        return 3;
    if (f<one>() + f<many>() != 2 || g<one>() + g<many, one>() + g<>() != 3)
        return 4;
    if (h<arr>() + k<one>() + k<many>() + m<tt>() != 4)
        return 5;
    if (ints<>() + ints<1>() + ts<int>() + ts<int, 1>() != 2)
        return 6;
    if (ns::probe(ns::box<ns::box<ns::A>>()) != 5)
        return 7;
    return 0;
}
