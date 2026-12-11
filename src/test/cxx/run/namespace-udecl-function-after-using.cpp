/* [namespace.udecl]/1, [over]/1: a function declared in a namespace after
   a using-declaration that introduced functions of its name is another
   overload of the name there; the introduced function's own namespace
   does not see it */
namespace M {
int f(float) { return 1; }
}
namespace N {
using M::f;
int f(int) { return 2; }
int f(double);
}
int N::f(double) { return 3; }
namespace M {
int g() { return f(1.0); }
}
namespace N {
int h() { return f(1.0f) * 100 + f(1) * 10 + f(1.0); }
}

int main()
{
    if (M::g() != 1)
        return 1;
    if (N::h() != 123)
        return 2;
    return 0;
}
