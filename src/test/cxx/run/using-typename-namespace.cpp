/* [namespace.udecl]/19: a using-declaration with typename at namespace
   and block scope declares a synonym of the type */
namespace A { struct a { int v = 7; }; typedef int number; }
namespace D {
using typename A::a;
using typename A::number;
number twice(a x) { return x.v * 2; }
using typename A::absent __attribute__((__using_if_exists__));
/* the class stays a class: an elaborated-type-specifier names it */
int read(struct a *p) { return p->v; }
}

int main()
{
    using typename A::number;
    number n = D::twice(D::a());
    struct D::a x = D::a();
    if (n != 14 || D::read(&x) != 7)
        return 1;
    return 0;
}
