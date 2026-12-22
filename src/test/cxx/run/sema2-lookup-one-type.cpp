/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.member.lookup]/3: type declarations are replaced by the
   types they designate (and using-declarations by the members), so a name that declares one type in two unrelated
   base classes is not ambiguous */
struct S {
    int v;
};
struct A {
    using U = S;
    typedef int T;
};
struct B {
    using U = S;
    typedef int T;
    using E = S;
};
struct D : A, B {
    U u;
    T t;
};
/* a class and an alias of it */
struct P {
    struct N {
        int n;
    };
};
struct Q {
    using N = P::N;
};
struct R : Q, P {
    N x;
};
template <class X> struct First {
    using value_type = X;
};
template <class X> struct Second {
    using value_type = X;
};
template <class X> struct Both : First<X>, Second<X> {
};
/* and one static member by two using-declarations */
struct V {
    static int s()
    {
        return 5;
    }
};
struct V1 : V {
    using V::s;
};
struct V2 : V {
    using V::s;
};
struct W : V1, V2 {
    int call()
    {
        return s();
    }
};
int main()
{
    D d;
    d.u.v = 1;
    d.t = 2;
    R r;
    r.x.n = 3;
    D::T sum = d.u.v + d.t + r.x.n;
    Both<int>::value_type more = 4;
    W w;
    return sum + more + w.call() != 15;
}
