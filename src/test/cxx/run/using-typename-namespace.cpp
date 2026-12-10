/* [namespace.udecl]/19: a using-declaration with typename at namespace
   and block scope declares a synonym of the type */
namespace A { struct a { int v = 7; }; typedef int number; }
namespace D {
using typename A::a;
using typename A::number;
number twice(a x) { return x.v * 2; }
}

int main()
{
    using typename A::number;
    number n = D::twice(D::a());
    if (n != 14)
        return 1;
    return 0;
}
