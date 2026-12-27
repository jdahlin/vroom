/* [temp.expl.spec]/16: the member templates of a member class template
   specialized for one A; their parameters are one level below its own */
template <class T1> struct A {
    template <class T2> struct B {
        template <class T3> int f(T3);
        int plain();
    };
};
template <> template <class X> struct A<int>::B {
    X held;
    template <class T> B(T t) : held(static_cast<X>(t)) {}
    template <class T> int f(T);
    template <class T> int size(T, X) { return sizeof(T) * 100 + sizeof(X); }
    template <class T> static int inside(T *) { return sizeof(T); }
};
template <> template <> template <class T> int A<int>::B<double>::f(T)
{
    return sizeof(T) + 40;
}

/* [dcl.link]/6: one function with C language linkage, of two namespaces */
namespace first
{
extern "C" int shared_c_function(int);
}
namespace second
{
extern "C" int shared_c_function(int i) { return i + 1; }
}

/* (static is directly contained in none of these) */
extern "C" {
static int internal() { return 6; }
struct Holder { static int member() { return 7; } };
}

/* [expr.prim.lambda.capture]/9: an init-capture in a default argument */
static int with_default(int i = [j = 3] { return j; }()) { return i; }

int main()
{
    A<int>::B<double> b(1);
    if (b.held != 1.0 || b.f('c') != 41)
        return 1;
    if (b.size('c', 2) != 108)
        return 2;
    short s = 0;
    if (A<int>::B<char>::inside(&s) != 2)
        return 3;
    if (first::shared_c_function(1) != 2)
        return 4;
    if (internal() != 6 || Holder::member() != 7)
        return 5;
    if (with_default() != 3)
        return 6;
    return 0;
}
