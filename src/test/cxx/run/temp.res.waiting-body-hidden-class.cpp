/* [temp.res]/9, [basic.scope.hiding]/2: a class or enumeration that a function
   or variable of its name declared after a template hides is not hidden in the
   template's body, analysed for its first specialization: not one of a scope
   further out, nor none, is found */
//% flags -std=c++20
struct st {
    int a[9];
};
struct made {
    int v;
};
namespace Brought {
struct late {
    char c[5];
};
}
namespace Used {
struct used {
    char c[6];
};
}
struct late {
    char c[2];
};
namespace N {
struct st {
    int a;
    static constexpr int number = 3;
};
struct only {
    char c[7];
};
enum en { one = 1 };
struct made {
    int v;
    made(int given) : v(given + 1) {}
};
using Used::used;
template <class T> int size(T) { return sizeof(st); }
template <class T> int object(T a)
{
    st s{a};
    return s.a + int(sizeof(s));
}
template <class T> int unhidden(T)
{
    only z;
    en e = one;
    return int(sizeof(z)) * 10 + e;
}
template <class T> int elaborated(T) { return sizeof(struct st); }
template <class T> int qualifier(T) { return st::number; }
template <class T> int function_style(T) { return made(4).v; }
template <class T> int introduced(T)
{
    using N::only;
    return sizeof(only) * 10 + sizeof(used);
}
/* (a class a using-declaration written later brings, hidden or not) */
template <class T> int not_yet(T) { return sizeof(late); }
template <class T> struct Member {
    int size() { return sizeof(st); }
    int object() { return st{8}.a; }
};
}
template <class T> int qualified(T)
{
    N::only z;
    return int(sizeof(z)) * 100 + int(sizeof(N::st)) * 10 + N::st::number;
}
template <class T> struct Derived : N::st {
    int base() { return st::a; }
};
namespace N {
int st(int);
int only = 1;
int en(int);
int made(int) { return 50; }
int used(int);
using Brought::late;
int late(int);
}
int main()
{
    if (N::size(0) != sizeof(int) || N::object(3) != 3 + int(sizeof(int)))
        return 1;
    if (N::unhidden(0) != 71 || N::elaborated(0) != sizeof(int))
        return 2;
    if (N::qualifier(0) != 3 || N::function_style(0) != 5)
        return 3;
    if (N::introduced(0) != 76 || N::not_yet(0) != 2)
        return 4;
    if (N::Member<int>().size() != sizeof(int) ||
        N::Member<int>().object() != 8)
        return 5;
    Derived<int> d;
    d.a = 6;
    return qualified(0) != 743 || d.base() != 6;
}
