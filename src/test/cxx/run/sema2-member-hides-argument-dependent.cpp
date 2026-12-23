/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.argdep]/1: a class member found by unqualified lookup, a
   static one too, leaves argument-dependent lookup nothing to add */
struct P {};
template <class T> int F(T *)
{
    return 1;
}
int F(P *)
{
    return 1;
}
struct Base {
    static int F(P *)
    {
        return 2;
    }
};
struct B : Base {
    using Base::F;
    int run()
    {
        P p;
        return F(&p);
    }
};
struct C {
    template <class T> static int F(T *)
    {
        return 3;
    }
    int run()
    {
        P p;
        return F(&p) + F<P>(&p);
    }
};
template <class T> struct D {
    static int F(P *)
    {
        return 4;
    }
    int run()
    {
        P p;
        return F(&p);
    }
};
struct E {
    static int F(P *)
    {
        return 5;
    }
    struct Inner {
        int run()
        {
            P p;
            return F(&p);
        }
    };
};

int main()
{
    int n = 0;
    n += B().run() != 2;
    n += C().run() != 6;
    n += D<int>().run() != 4;
    n += E::Inner().run() != 5;
    return n;
}
