/* [namespace.udir]/2: a block's using-directive makes names appear as if in
   the nearest enclosing namespace of both, which the class's members hide;
   [basic.lookup.udir]/1: only namespace names are considered */
namespace N {
namespace X {
int s = 40;
int only = 2;
}
struct s {
    int only = 1;
    int f()
    {
        using namespace N::X;
        s copy;
        return copy.only + only;
    }
    int g()
    {
        using namespace X;
        namespace Y = N::X;
        return Y::s + X::only;
    }
};
}
struct A {
    static int f()
    {
        namespace M = N;
        return M::s().f() + M::s().g();
    }
};
int main()
{
    return A::f() - 44;
}
